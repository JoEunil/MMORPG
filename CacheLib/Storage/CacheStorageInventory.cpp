module;

#include <cstring>
#include <cstdint>

module Cache.Storage.Inventory;
import <limits>;
import <algorithm>;
import <iterator>;
import <memory>;
import <utility>;
import <istream>;
import <ranges>;
import <mutex>;
import <shared_mutex>;
import <tuple>;
import <array>;
import <functional>;
import Cache.DB.IWorker;
import Cache.DB.Connection;
import Cache.DB.StatementId;
import Cache.DB.IResultReader;
import Cache.Config;
import Core.Packet.Config;
import Core.Interface.IItemData;
import Cache.Storage;
import Cache.Storage.Inventory;
import Cache.Persistence.FlushCommand;
import Cache.Storage.InventoryCodec;
import Core.LoggerGlobal;

namespace Cache {
    bool CacheStorageInventory::RestoreEntry(uint64_t characterID, InventoryData& rec) {
        auto entry = Lock(characterID & SHARD_SIZE_MASK, Key{characterID});
        return entry.InsertDirty(rec);
    }
    CACHE_STATUS CacheStorageInventory::LoadFromDB(uint16_t shardIndex, const Key& key) {
        switch (BeginLoad(shardIndex, key)) {
        case LoadClaim::Reading: return CACHE_STATUS::DB_READING;
        case LoadClaim::Present: return CACHE_STATUS::AVAILABLE;
        case LoadClaim::Claimed: break;
        }
        return StartLoad(shardIndex, key);
    }

    CACHE_STATUS CacheStorageInventory::StartLoad(uint16_t shardIndex, const Key& key) {
        const auto enqueueResult = dbWorker.Enqueue([this, shardIndex, key](DBConnectionGame* conn) {
            auto res = conn->ExecuteSelect(StatementId::SelectInventory, key.characterID);
            if (!res) {
                CompleteLoad(shardIndex, key, nullptr);
                return;
            }
            InventoryData loaded = EMPTY_INVENTORY; // 제약: 행이 없는 조회 성공은 빈 인벤토리다. 읽기 실패와 구분한다.
            if (res->next()) {
                std::unique_ptr<std::istream> blobStream(res->getBlob("inventory"));
                if (!blobStream) throw std::runtime_error("Inventory blob is null.");
                loaded = ReadInventory(*blobStream, items);
            }
            CompleteLoad(shardIndex, key, &loaded);
        }, [this, shardIndex, key] { CompleteLoad(shardIndex, key, nullptr); });
        if (enqueueResult != DBEnqueueResult::Queued) {
            CompleteLoad(shardIndex, key, nullptr);
            return CACHE_STATUS::EMPTY;
        }
        return CACHE_STATUS::DB_READING;
    }

    InventoryRead CacheStorageInventory::GetOrLoad(uint16_t shardIndex, const Key& key) {
        const auto read = TryGet(shardIndex, key);
        if (read.status != CACHE_STATUS::EMPTY)
            return read;

        const auto status = LoadFromDB(shardIndex, key);
        return status == CACHE_STATUS::AVAILABLE ? TryGet(shardIndex, key) : InventoryRead{.status = status};
    }

    InventoryRead CacheStorageInventory::Getter(uint64_t characterID) {
        return GetOrLoad(characterID & SHARD_SIZE_MASK, Key{characterID});
    }

    Core::EquipmentStateResult CacheStorageInventory::EquipmentOf(const InventoryData& inventory) {
        return Core::EquipmentStateResult{
            .status = Core::EquipmentOperationStatus::Success,
            .weaponID = inventory.equippedWeaponItemID,
            .shieldID = inventory.equippedShieldItemID,
            .bodyID = inventory.equippedBodyItemID
        };
    }

    namespace {
        constexpr int NO_SLOT = -1;

        int FindStackOrEmptySlot(const InventoryData& inv, uint32_t itemID) {
            int firstEmpty = NO_SLOT;
            for (int i = 0; i < Core::MAX_INVENTORY_ITEMS; ++i) {
                if (inv.items[i].itemID == itemID)
                    return i;
                if (firstEmpty == NO_SLOT && inv.items[i].itemID == 0)
                    firstEmpty = i;
            }
            return firstEmpty;
        }
    }

    static bool IsEquipped(const InventoryData& inventory, uint32_t itemID) {
        return inventory.equippedWeaponItemID == itemID ||
            inventory.equippedShieldItemID == itemID ||
            inventory.equippedBodyItemID == itemID;
    }

    void CacheStorageInventory::AppendInventoryWal(uint64_t characterID, InventoryData& image) {
        if (!m_walFn)
            return;
        if (const auto lsn = m_walFn(characterID, image); lsn != 0)
            image.lastLsn = lsn;
    }

    void CacheStorageInventory::Commit(Access& entry, InventoryData& image) {
        AppendInventoryWal(entry.GetKey().characterID, image);

        *entry.Available() = image;
        entry.MarkDirty();
    }

    ItemChange ApplyItemChange(InventoryData& inventory, uint32_t itemID, int32_t delta) {
        if (delta < 0 && IsEquipped(inventory, itemID))
            return {ItemChangeStatus::Equipped};
        const int slot = FindStackOrEmptySlot(inventory, itemID);
        if (slot == NO_SLOT)
            return {delta < 0 ? ItemChangeStatus::NotEnough : ItemChangeStatus::NoSlot};

        auto& item = inventory.items[slot];
        const bool exists = item.itemID == itemID;
        const int32_t current = exists ? item.quantity : 0;
        const int32_t next = current + delta;
        const auto slotIndex = static_cast<uint16_t>(slot);
        if (next < 0)
            return {ItemChangeStatus::NotEnough, slotIndex, static_cast<uint16_t>(current)};
        if (next > std::numeric_limits<uint16_t>::max())
            return {ItemChangeStatus::Overflow, slotIndex, static_cast<uint16_t>(current)};

        if (next == 0) {
            if (exists) {
                item = EMPTY_SLOT;
                --inventory.count;
            }
        } else {
            if (!exists) {
                item.itemID = itemID;
                item.slot = static_cast<uint8_t>(slot);
                ++inventory.count;
            }
            item.quantity = static_cast<uint16_t>(next);
        }
        return {ItemChangeStatus::Applied, slotIndex, static_cast<uint16_t>(next)};
    }

    Core::ItemOperationResult CacheStorageInventory::ChangeItem(Access& entry, uint32_t itemID, int32_t quantity) {
        const auto* inventory = entry.Available();
        if (!inventory)
            return Core::ItemOperationResult{.status = Core::ItemOperationStatus::Busy};
        auto image = *inventory;
        const auto change = ApplyItemChange(image, itemID, quantity);
        switch (change.status) {
        case ItemChangeStatus::Applied:
            Commit(entry, image);
            return Core::ItemOperationResult{.status = Core::ItemOperationStatus::Success, .remainingQuantity = change.quantity};
        case ItemChangeStatus::Equipped:
        case ItemChangeStatus::NotEnough:
            return Core::ItemOperationResult{.status = Core::ItemOperationStatus::Missing, .remainingQuantity = change.quantity};
        default:
            return Core::ItemOperationResult{.status = Core::ItemOperationStatus::Full, .remainingQuantity = change.quantity};
        }
    }

    static void LogRejectedChange(const char* func, uint64_t characterID, uint32_t itemID, ItemChangeStatus status) {
        const char* reason = status == ItemChangeStatus::NoSlot ? "inventory full"
            : status == ItemChangeStatus::NotEnough ? "not enough item"
            : status == ItemChangeStatus::Overflow ? "quantity overflow" : "equipped item";
        Core::gameLogger->LogInfo("CacheStorageInventory", reason, {{"func", func}, {"char_id", characterID}, {"item_id", itemID}});
    }

    Core::EquipmentStateResult CacheStorageInventory::GetEquipmentState(uint64_t characterID) {
        if (characterID == 0) return Core::EquipmentStateResult{.status = Core::EquipmentOperationStatus::Unsupported};
        const auto result = Getter(characterID);
        if (result.status == CACHE_STATUS::AVAILABLE)
            return EquipmentOf(result.data);
        return Core::EquipmentStateResult{.status = result.status == CACHE_STATUS::EMPTY ? Core::EquipmentOperationStatus::StorageFailure : Core::EquipmentOperationStatus::Busy};
    }

    void CacheStorageInventory::LoadEquipmentState(uint64_t characterID, std::function<void(Core::EquipmentStateResult)> completed) {
        if (!completed) return;
        if (characterID == 0) { completed(Core::EquipmentStateResult{.status = Core::EquipmentOperationStatus::Unsupported}); return; }
        const uint16_t index = characterID & SHARD_SIZE_MASK;
        bool load = false;
        Core::EquipmentStateResult result{.status = Core::EquipmentOperationStatus::Busy};
        const Key key{characterID};
        {
            auto entry = Lock(index, key);
            const auto claim = entry.BeginLoad();
            if (claim == LoadClaim::Present) {
                if (const auto* inventory = entry.Available())
                    result = EquipmentOf(*inventory);
            } else {
                pendingEquipmentLoads[index][characterID].push_back(std::move(completed));
                if (claim == LoadClaim::Reading) return;
                load = true;
            }
        }
        if (load) {
            StartLoad(index, key);
            return;
        }
        completed(result);
    }

    Core::EquipmentStateResult CacheStorageInventory::EquipItem(uint64_t characterID, uint8_t slot, uint32_t itemID) {
        const auto equipmentSlot = static_cast<Data::EquipmentSlot>(slot);
        if (!items.CanEquip(equipmentSlot, itemID))
            return Core::EquipmentStateResult{.status = Core::EquipmentOperationStatus::Unsupported};
        const auto ready = GetEquipmentState(characterID);
        if (ready.status != Core::EquipmentOperationStatus::Success) return ready;
        auto entry = Lock(characterID & SHARD_SIZE_MASK, Key{characterID});
        const auto* inventory = entry.Available();
        if (!inventory)
            return Core::EquipmentStateResult{.status = Core::EquipmentOperationStatus::Busy};
        if (itemID != 0) {
            bool owned = false;
            for (const auto& item : inventory->items)
                if (item.itemID == itemID && item.quantity > 0) { owned = true; break; }
            if (!owned) return Core::EquipmentStateResult{.status = Core::EquipmentOperationStatus::Missing};
        }
        auto image = *inventory;
        uint32_t& equipped = equipmentSlot == Data::EquipmentSlot::Weapon ? image.equippedWeaponItemID : equipmentSlot == Data::EquipmentSlot::Shield ? image.equippedShieldItemID : image.equippedBodyItemID;
        if (equipped == itemID)
            return EquipmentOf(image);
        equipped = itemID;
        Commit(entry, image);
        return EquipmentOf(image);
    }

    Core::ItemOperationResult CacheStorageInventory::ConsumeItem(uint64_t characterID, uint32_t itemID) {
        auto entry = Lock(characterID & SHARD_SIZE_MASK, Key{characterID});
        return ChangeItem(entry, itemID, -1);
    }

    void CacheStorageInventory::GrantItem(uint64_t characterID, uint32_t itemID, uint16_t quantity,
        std::function<void(Core::ItemOperationResult)> completed) {
        const uint16_t index = characterID & SHARD_SIZE_MASK;
        bool load = false;
        Core::ItemOperationResult result{.status = Core::ItemOperationStatus::StorageFailure};
        if (characterID != 0 && itemID != 0 && quantity != 0) {
            auto entry = Lock(index, Key{characterID});
            const auto claim = entry.BeginLoad();
            if (claim == LoadClaim::Present) {
                // 제약: 기록 중인 세대는 그대로 두고 LRU로만 되돌린다. 완료 콜백이 이 항목을 지우지 않게 된다.
                entry.RestoreEvicting();
                result = ChangeItem(entry, itemID, quantity);
            } else {
                pendingRewards[index][characterID].push_back(PendingReward{.itemID = itemID, .quantity = quantity, .completed = std::move(completed)});
                if (claim == LoadClaim::Reading) return;
                load = true;
            }
        }
        if (load) {
            StartLoad(index, Key{characterID});
            return;
        }
        if (completed) completed(result);
    }

    void CacheStorageInventory::CompleteLoad(uint16_t index, Key key, const InventoryData* loaded) {
        std::vector<PendingReward> rewards;
        std::vector<Core::ItemOperationResult> results;
        std::vector<std::function<void(Core::EquipmentStateResult)>> equipmentLoads;
        Core::EquipmentStateResult equipmentState{.status = Core::EquipmentOperationStatus::StorageFailure};
        {
            auto entry = Lock(index, key);
            entry.ApplyLoadResult(loaded);
            if (const auto* inventory = entry.Available(); loaded && inventory)
                equipmentState = EquipmentOf(*inventory);
            if (auto equipment = pendingEquipmentLoads[index].extract(key.characterID); equipment) {
                equipmentLoads = std::move(equipment.mapped());
            }
            if (auto pending = pendingRewards[index].extract(key.characterID); pending) {
                rewards = std::move(pending.mapped());
                results.reserve(rewards.size());
                for (const auto& reward : rewards)
                    results.push_back(loaded ? ChangeItem(entry, reward.itemID, reward.quantity)
                        : Core::ItemOperationResult{.status = Core::ItemOperationStatus::StorageFailure});
            }
        }
        for (size_t i = 0; i < rewards.size(); ++i)
            if (rewards[i].completed) rewards[i].completed(results[i]);
        for (auto& completed : equipmentLoads) completed(equipmentState);
    }

    InventoryChange CacheStorageInventory::PartialUpdate(uint64_t characterID, uint32_t itemID, uint8_t op, int32_t change) {
        const bool validOp = op == 1 ? change > 0 : op == 2;
        if (itemID == 0 || change == 0 || !validOp
            || change < -static_cast<int32_t>(std::numeric_limits<uint16_t>::max()) || change > std::numeric_limits<uint16_t>::max())
            return { CACHE_STATUS::BLOCKED, 0, 0, 0 };
        const Key key{characterID};
        const uint16_t shardIndex = characterID & SHARD_SIZE_MASK;
        const auto status = GetOrLoad(shardIndex, key).status;
        if (status != CACHE_STATUS::AVAILABLE)
            return {status, 0, 0, 0};

        auto entry = Lock(shardIndex, key);
        const auto* inventory = entry.Available();
        if (!inventory)
            return {entry.Status(), 0, 0, 0};

        auto image = *inventory;
        const auto result = ApplyItemChange(image, itemID, change);
        if (result.status != ItemChangeStatus::Applied) {
            LogRejectedChange(__func__, characterID, itemID, result.status);
            return {CACHE_STATUS::BLOCKED, 0, 0, 0};
        }
        Commit(entry, image);
        return {CACHE_STATUS::AVAILABLE, itemID, result.slot, result.quantity};
    }

    std::unique_ptr<FlushCommand> CacheStorageInventory::GetFlushCommand(Key key, Result result) const {
        auto command = std::make_unique<FlushCommand>();
        command->stmtID = StatementId::UpdateInventory;
        command->generation = result.flush.generation;
        auto blob = EncodeInventory(result.data, items);

        command->params.emplace_back(std::move(blob));
        command->params.emplace_back(key.characterID);
        return command;
    }

    CACHE_STATUS CacheStorageInventory::DeliverItem(uint64_t characterID, uint64_t event_id, uint32_t itemID, uint32_t quantity) {
        if (event_id == 0 || itemID == 0 || quantity == 0 || quantity > std::numeric_limits<uint16_t>::max())
            return CACHE_STATUS::BLOCKED;
        const Key key{characterID};
        const uint16_t shardIndex = characterID & SHARD_SIZE_MASK;
        const auto status = GetOrLoad(shardIndex, key).status;
        if (status != CACHE_STATUS::AVAILABLE)
            return status;

        auto entry = Lock(shardIndex, key);
        const auto* inventory = entry.Available();
        if (!inventory)
            return entry.Status();

        // 제약: outbox 조회와 배송이 원자적이지 않고, CLAIM 뒤 head가 전진해 구간 밖으로 밀린 event_id도 다시 올 수 있어 링 전체를 검사한다.
        if (std::ranges::find(inventory->recentEventIds, event_id) != std::end(inventory->recentEventIds)) {
            Core::gameLogger->LogInfo("CacheStorageInventory", "event duplicated", {{"func", __func__}, {"char_id", characterID}, {"event_id", event_id}});
            // 이미 반영된 배송이다. CLAIM은 flush가 맡으므로 다시 flush되게만 한다.
            entry.MarkDirty();
            return CACHE_STATUS::DUPLICATED;
        }

        if (inventory->head == inventory->tail && inventory->lastOp) {
            Core::gameLogger->LogInfo("CacheStorageInventory", "event ring full", {{"func", __func__}, {"char_id", characterID}});
            return CACHE_STATUS::BLOCKED;
        }

        auto image = *inventory;
        const auto result = ApplyItemChange(image, itemID, static_cast<int32_t>(quantity));
        if (result.status != ItemChangeStatus::Applied) {
            LogRejectedChange(__func__, characterID, itemID, result.status);
            return CACHE_STATUS::BLOCKED;
        }

        // 제약: event_id를 아이템과 같은 blob에 기록해야 flush 한 번에 함께 저장된다.
        image.recentEventIds[image.tail] = event_id;
        image.tail = (image.tail + 1) & RING_SIZE_MASK;
        image.lastOp = true; // push

        Commit(entry, image);
        return CACHE_STATUS::AVAILABLE;
    }

    bool CacheStorageInventory::AdvanceInboxHead(uint16_t shardIndex, Key key, uint8_t snapshotHead, uint8_t claimedCnt) {
        auto entry = Lock(shardIndex, key);
        const auto* inventory = entry.Available();
        // 제약: 다른 CLAIM 처리가 이미 head를 옮겼으면 적용하지 않는다. 두 번 전진하면 CLAIM되지 않은 event가 빠진다.
        if (!inventory || inventory->head != snapshotHead)
            return false;
        auto image = *inventory;
        image.head = (snapshotHead + claimedCnt) & RING_SIZE_MASK;
        image.lastOp = false;

        Commit(entry, image);
        return true;
    }
}

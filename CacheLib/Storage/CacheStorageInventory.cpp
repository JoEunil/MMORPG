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
import Cache.DB.Config;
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
        Key key;
        key.characterID = characterID;
        auto shardIndex = characterID & SHARD_SIZE_MASK;
        auto& shard = m_shards[shardIndex];
        std::lock_guard<std::mutex> lock(shard.mutex);

        auto it = shard.cache_data.find(key);
        if (it != shard.cache_data.end()) {
            return false;
        }

        shard.lru_list.push_front(key);
        shard.lru_pos[key] = shard.lru_list.begin();

        auto& item = shard.cache_data[key];
        item.data = rec;
        item.state = EntryState::Available;
        MarkDirtyLocked(shard, key, item);

        EvictOverflowLocked(shard, key);
        return true;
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
            Result result;
            auto res = conn->ExecuteSelect(StatementId::SelectInventory, key.characterID);
            if (!res) {
                CompleteLoad(shardIndex, key, nullptr);
                return;
            }
            if (!res->next()) {
                // 제약: 행이 없는 조회 성공은 빈 인벤토리다. 읽기 실패와 구분한다.
                result.data = EMPTY_INVENTORY;
            } else {
                std::unique_ptr<std::istream> blobStream(res->getBlob("inventory"));
                if (!blobStream) throw std::runtime_error("Inventory blob is null.");
                result.data = ReadInventory(*blobStream, items);
            }
            CompleteLoad(shardIndex, key, &result);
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

    bool CacheStorageInventory::AppendInventoryWal(uint64_t characterID, InventoryData& image) {
        if (!m_walFn)
            return false;

        const auto lsn = m_walFn(characterID, image);
        if (lsn == 0)
            return false;

        image.lastLsn = lsn;
        return true;
    }

    void CacheStorageInventory::CommitInventoryLocked(CacheShard<Key, Result, KeyHash>& shard, const Key& key, Result& entry, InventoryData& image) {
        AppendInventoryWal(key.characterID, image);

        entry.data = image;
        MarkDirtyLocked(shard, key, entry);
    }

    Core::ItemOperationResult CacheStorageInventory::ChangeItemLocked(uint16_t shardIndex, Key key, uint32_t itemID, int32_t quantity) {
        auto& shard = m_shards[shardIndex];
        auto found = shard.cache_data.find(key);
        if (found == shard.cache_data.end() || found->second.state != EntryState::Available)
            return Core::ItemOperationResult{.status = Core::ItemOperationStatus::Busy};
        auto& result = found->second;
        if (quantity < 0 && IsEquipped(result.data, itemID))
            return Core::ItemOperationResult{.status = Core::ItemOperationStatus::Missing};
        auto image = result.data;
        const int slot = FindStackOrEmptySlot(image, itemID);
        if (slot == NO_SLOT) return Core::ItemOperationResult{.status = quantity < 0 ? Core::ItemOperationStatus::Missing : Core::ItemOperationStatus::Full};
        auto& item = image.items[slot];
        const int current = item.itemID == itemID ? item.quantity : 0;
        const int next = current + quantity;
        if (next < 0) return Core::ItemOperationResult{.status = Core::ItemOperationStatus::Missing, .remainingQuantity = static_cast<uint16_t>(current)};
        if (next > std::numeric_limits<uint16_t>::max()) return Core::ItemOperationResult{.status = Core::ItemOperationStatus::Full, .remainingQuantity = static_cast<uint16_t>(current)};
        if (next == 0) {
            if (item.itemID != 0) { item = EMPTY_SLOT; --image.count; }
        } else {
            if (item.itemID == 0) { item.itemID = itemID; item.slot = static_cast<uint8_t>(slot); ++image.count; }
            item.quantity = static_cast<uint16_t>(next);
        }
        CommitInventoryLocked(shard, key, result, image);
        return Core::ItemOperationResult{.status = Core::ItemOperationStatus::Success, .remainingQuantity = static_cast<uint16_t>(next)};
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
        auto& shard = m_shards[index];
        bool load = false;
        Core::EquipmentStateResult result{.status = Core::EquipmentOperationStatus::Busy};
        const Key key{characterID};
        {
            std::lock_guard lock(shard.mutex);
            const auto claim = BeginLoadLocked(shard, key);
            if (claim == LoadClaim::Present) {
                const auto& entry = shard.cache_data.find(key)->second;
                if (entry.state == EntryState::Available)
                    result = EquipmentOf(entry.data);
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
        const uint16_t index = characterID & SHARD_SIZE_MASK;
        auto& shard = m_shards[index];
        std::lock_guard lock(shard.mutex);
        const auto found = shard.cache_data.find(Key{characterID});
        if (found == shard.cache_data.end() || found->second.state != EntryState::Available)
            return Core::EquipmentStateResult{.status = Core::EquipmentOperationStatus::Busy};
        auto& result = found->second;
        if (itemID != 0) {
            bool owned = false;
            for (const auto& item : result.data.items)
                if (item.itemID == itemID && item.quantity > 0) { owned = true; break; }
            if (!owned) return Core::EquipmentStateResult{.status = Core::EquipmentOperationStatus::Missing};
        }
        auto image = result.data;
        uint32_t& equipped = equipmentSlot == Data::EquipmentSlot::Weapon ? image.equippedWeaponItemID : equipmentSlot == Data::EquipmentSlot::Shield ? image.equippedShieldItemID : image.equippedBodyItemID;
        if (equipped == itemID)
            return EquipmentOf(image);
        equipped = itemID;
        CommitInventoryLocked(shard, found->first, result, image);
        return EquipmentOf(image);
    }

    Core::ItemOperationResult CacheStorageInventory::ConsumeItem(uint64_t characterID, uint32_t itemID) {
        const uint16_t index = characterID & SHARD_SIZE_MASK;
        std::lock_guard lock(m_shards[index].mutex);
        return ChangeItemLocked(index, Key{characterID}, itemID, -1);
    }

    void CacheStorageInventory::GrantItem(uint64_t characterID, uint32_t itemID, uint16_t quantity,
        std::function<void(Core::ItemOperationResult)> completed) {
        const uint16_t index = characterID & SHARD_SIZE_MASK;
        auto& shard = m_shards[index];
        bool load = false;
        Core::ItemOperationResult result{.status = Core::ItemOperationStatus::StorageFailure};
        {
            std::lock_guard lock(shard.mutex);
            if (characterID != 0 && itemID != 0 && quantity != 0) {
                const Key key{characterID};
                const auto claim = BeginLoadLocked(shard, key);
                if (claim == LoadClaim::Present) {
                    // 제약: 기록 중인 세대는 그대로 두고 LRU로만 되돌린다. 완료 콜백이 이 항목을 지우지 않게 된다.
                    RestoreEvictingEntryLocked(shard, key, shard.cache_data.find(key)->second);
                    result = ChangeItemLocked(index, key, itemID, quantity);
                } else {
                    pendingRewards[index][characterID].push_back(PendingReward{.itemID = itemID, .quantity = quantity, .completed = std::move(completed)});
                    if (claim == LoadClaim::Reading) return;
                    load = true;
                }
            }
        }
        if (load) {
            StartLoad(index, Key{characterID});
            return;
        }
        if (completed) completed(result);
    }

    void CacheStorageInventory::CompleteLoad(uint16_t index, Key key, const Result* loaded) {
        std::vector<PendingReward> rewards;
        std::vector<Core::ItemOperationResult> results;
        std::vector<std::function<void(Core::EquipmentStateResult)>> equipmentLoads;
        Core::EquipmentStateResult equipmentState{.status = Core::EquipmentOperationStatus::StorageFailure};
        auto& shard = m_shards[index];
        {
            std::lock_guard lock(shard.mutex);
            ApplyLoadResultLocked(shard, key, loaded);
            const auto current = shard.cache_data.find(key);
            if (loaded && current != shard.cache_data.end() && current->second.state == EntryState::Available)
                equipmentState = EquipmentOf(current->second.data);
            if (auto equipment = pendingEquipmentLoads[index].extract(key.characterID); equipment) {
                equipmentLoads = std::move(equipment.mapped());
            }
            if (auto pending = pendingRewards[index].extract(key.characterID); pending) {
                rewards = std::move(pending.mapped());
                results.reserve(rewards.size());
                for (const auto& reward : rewards)
                    results.push_back(loaded ? ChangeItemLocked(index, key, reward.itemID, reward.quantity)
                        : Core::ItemOperationResult{.status = Core::ItemOperationStatus::StorageFailure});
            }
        }
        for (size_t i = 0; i < rewards.size(); ++i)
            if (rewards[i].completed) rewards[i].completed(results[i]);
        for (auto& completed : equipmentLoads) completed(equipmentState);
    }

    static CACHE_STATUS ValidatePartialUpdate(const InventoryCacheItem& entry, uint32_t itemID, uint8_t op, int32_t change) {
        if (entry.state != EntryState::Available)
            return ToStatus(entry.state);

        if (change < 0 && IsEquipped(entry.data, itemID))
            return CACHE_STATUS::BLOCKED;
        if (op != 1 && op != 2)
            return CACHE_STATUS::BLOCKED;

        return CACHE_STATUS::AVAILABLE;
    }

    InventoryChange CacheStorageInventory::PartialUpdate(uint64_t characterID, uint32_t itemID, uint8_t op, int32_t change) {
        if (itemID == 0 || change == 0 || change < -static_cast<int32_t>(std::numeric_limits<uint16_t>::max()) || change > std::numeric_limits<uint16_t>::max() || (op == 1 && change < 0))
            return { CACHE_STATUS::BLOCKED, 0, 0, 0 };
        const Key key{characterID};
        const uint16_t shardIndex = characterID & SHARD_SIZE_MASK;
        const auto status = GetOrLoad(shardIndex, key).status;
        if (status != CACHE_STATUS::AVAILABLE)
            return {status, 0, 0, 0};

        auto& shard = m_shards[shardIndex];
        std::unique_lock<std::mutex> lock(shard.mutex);

        auto it = shard.cache_data.find(key);
        if (it == shard.cache_data.end())
            return { CACHE_STATUS::EMPTY, 0, 0, 0 };
        auto& res = it->second;
        if (const auto validation = ValidatePartialUpdate(res, itemID, op, change); validation != CACHE_STATUS::AVAILABLE)
            return {validation, 0, 0, 0};

        const int slot = FindStackOrEmptySlot(res.data, itemID);
        if (slot == NO_SLOT) {
            Core::gameLogger->LogInfo("CacheStorageInventory", "inventory full", {{"func", __func__}, {"char_id", characterID}});
            return {CACHE_STATUS::BLOCKED, 0, 0, 0};
        }

        auto& itemSlot = res.data.items[slot];
        const bool exists = itemSlot.itemID == itemID;
        const int32_t currentQuantity = exists ? itemSlot.quantity : 0;
        const int32_t newQuantity = currentQuantity + change;
        if (newQuantity < 0) {
            Core::gameLogger->LogInfo("CacheStorageInventory", "not enough item", {{"func", __func__}, {"char_id", characterID}, {"item_id", itemID}});
            return {CACHE_STATUS::BLOCKED, 0, 0, 0};
        }
        if (newQuantity > std::numeric_limits<uint16_t>::max()) {
            Core::gameLogger->LogInfo("CacheStorageInventory", "quantity overflow", {{"func", __func__}, {"char_id", characterID}, {"item_id", itemID}});
            return {CACHE_STATUS::BLOCKED, 0, 0, 0};
        }

        if (newQuantity == 0) {
            if (exists) {
                itemSlot = EMPTY_SLOT;
                res.data.count--;
            }
        } else {
            if (!exists) {
                itemSlot.itemID = itemID;
                itemSlot.slot = static_cast<uint8_t>(slot);
                res.data.count++;
            }
            itemSlot.quantity = static_cast<uint16_t>(newQuantity);
        }

        AppendInventoryWal(key.characterID, res.data);
        MarkDirtyLocked(shard, key, res);
        return {CACHE_STATUS::AVAILABLE, itemID, static_cast<uint16_t>(slot), static_cast<uint16_t>(newQuantity)};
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

        auto& shard = m_shards[shardIndex];
        std::unique_lock<std::mutex> lock(shard.mutex);

        auto it = shard.cache_data.find(key);
        if (it == shard.cache_data.end())
            return CACHE_STATUS::EMPTY;
        auto& res = it->second;
        if (res.state != EntryState::Available)
            return ToStatus(res.state);

        // 제약: outbox 조회와 배송이 원자적이지 않고, CLAIM 뒤 head가 전진해 구간 밖으로 밀린 event_id도 다시 올 수 있어 링 전체를 검사한다.
        if (std::ranges::find(res.data.recentEventIds, event_id) != std::end(res.data.recentEventIds)) {
            Core::gameLogger->LogInfo("CacheStorageInventory", "event duplicated", {{"func", __func__}, {"char_id", characterID}, {"event_id", event_id}});
            // 이미 반영된 배송이다. CLAIM은 flush가 맡으므로 다시 flush되게만 한다.
            MarkDirtyLocked(shard, key, res);
            return CACHE_STATUS::DUPLICATED;
        }

        if (res.data.head == res.data.tail && res.data.lastOp) {
            Core::gameLogger->LogInfo("CacheStorageInventory", "event ring full", {{"func", __func__}, {"char_id", characterID}});
            return CACHE_STATUS::BLOCKED;
        }

        const int slot = FindStackOrEmptySlot(res.data, itemID);
        if (slot == NO_SLOT) {
            Core::gameLogger->LogInfo("CacheStorageInventory", "inventory full", {{"func", __func__}, {"char_id", characterID}});
            return CACHE_STATUS::BLOCKED;
        }

        auto& itemSlot = res.data.items[slot];
        uint32_t newQuantity = (itemSlot.itemID == itemID ? itemSlot.quantity : 0) + quantity;
        if (newQuantity > std::numeric_limits<uint16_t>::max()) {
            Core::gameLogger->LogInfo("CacheStorageInventory", "quantity overflow", {{"func", __func__}, {"char_id", characterID}, {"item_id", itemID}});
            return CACHE_STATUS::BLOCKED;
        }

        if (itemSlot.itemID != itemID) { // 새 슬롯
            itemSlot.itemID = itemID;
            itemSlot.slot = static_cast<uint8_t>(slot);
            res.data.count++;
        }
        itemSlot.quantity = static_cast<uint16_t>(newQuantity);

        // 제약: event_id를 아이템과 같은 blob에 기록해야 flush 한 번에 함께 저장된다.
        res.data.recentEventIds[res.data.tail] = event_id;
        res.data.tail = (res.data.tail + 1) & RING_SIZE_MASK;
        res.data.lastOp = true; // push

        AppendInventoryWal(key.characterID, res.data);
        MarkDirtyLocked(shard, key, res);
        return CACHE_STATUS::AVAILABLE;
    }

    bool CacheStorageInventory::AdvanceInboxHead(uint16_t shardIndex, Key key, uint8_t snapshotHead, uint8_t claimedCnt) {
        auto& shard = m_shards[shardIndex];
        std::lock_guard<std::mutex> lock(shard.mutex);
        auto it = shard.cache_data.find(key);
        if (it == shard.cache_data.end())
            return false;
        auto& res = it->second;
        if (res.state != EntryState::Available)
            return false;
        // 제약: 다른 CLAIM 처리가 이미 head를 옮겼으면 적용하지 않는다. 두 번 전진하면 CLAIM되지 않은 event가 빠진다.
        if (res.data.head != snapshotHead)
            return false;
        res.data.head = (snapshotHead + claimedCnt) & RING_SIZE_MASK;
        res.data.lastOp = false;

        AppendInventoryWal(key.characterID, res.data);
        MarkDirtyLocked(shard, key, res);
        return true;
    }
}

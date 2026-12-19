module;

#include <cstddef>

export module Cache.Storage.Inventory;
import <tuple>;
import <memory>;
import <functional>;
import <array>;
import <vector>;
import <iomanip>;
import <sstream>;
import <utility>;
import <unordered_map>;
import Core.Interface.IItemData;
import Cache.Storage;
import Cache.Config;
import Core.Packet.Config;
import Cache.Persistence.FlushCommand;
import Cache.DB.Config;
import Cache.DB.Connection;
import Cache.DB.IWorker;
import Core.Interface.ICachedClock;
import Core.Cache.Message.Types;
import Core.Interface.IInventoryOperations;

export namespace Cache {
    constexpr size_t RING_SIZE = 32;
    constexpr size_t RING_SIZE_MASK = 31;
    inline constexpr uint32_t INVENTORY_EQUIPMENT_TAG = 0x32514549; // IEQ2
    struct InventoryData {
        uint16_t count;
        Core::MsgInventoryItem items[Core::MAX_INVENTORY_ITEMS];
        // 제약: DB blob에 메모리 배치 그대로 저장하므로 고정 크기 배열만 쓴다.
        uint64_t recentEventIds[RING_SIZE]; // 배송 중복 방지 링. 가득 차면 배송을 막는다.
        uint8_t  head; // CLAIM이 끝난 위치
        uint8_t  tail;
        bool lastOp; // true: push, false: pop. head == tail일 때 가득 참과 빔을 구분한다.
        uint64_t lastLsn;
        uint32_t equipmentFormatTag = INVENTORY_EQUIPMENT_TAG;
        uint32_t equippedWeaponItemID = 0;
        uint32_t equippedShieldItemID = 0;
        uint32_t equippedBodyItemID = 0;
    };

    constexpr Core::MsgInventoryItem EMPTY_SLOT = { 0, 0, 0 };
    constexpr InventoryData EMPTY_INVENTORY = {
        0,
        {}
    };

    struct InventoryKey {
        uint64_t characterID;
        bool operator==(const InventoryKey& other) const noexcept {
            return characterID == other.characterID;
        }
        bool operator<(const InventoryKey& other) const noexcept {
            return characterID < other.characterID;
        }
    };
    struct InventoryKeyHash {
        std::size_t operator()(const InventoryKey& key) const noexcept {
            return std::hash<uint64_t>()(key.characterID);
        }
    };

    using InventoryCacheItem = CacheItem<InventoryData>;
    using InventoryRead = CacheRead<InventoryData>;

    struct InventoryChange {
        CACHE_STATUS status;
        uint32_t itemID;
        uint16_t slot;
        uint16_t quantity; // 변경 후 수량
    };

    // 정책: 변경마다 전체 이미지를 WAL에 남긴다. WAL 기록에 실패해도 메모리 변경과 dirty 등록은 유지하고 DB flush로 저장한다.
    // 정책: 배송은 event_id 링으로 중복을 막고, 링이 가득 차면 CLAIM이 끝날 때까지 배송을 막는다.
    class CacheStorageInventory : public CacheStorage<InventoryKey, InventoryCacheItem, InventoryKeyHash>, public Core::IInventoryOperations {
        using Key = InventoryKey;
        using KeyHash = InventoryKeyHash;
        using Result = InventoryCacheItem;
        const Core::IItemData& items;
        std::function<uint64_t(uint64_t, const InventoryData&)>  m_walFn;

        struct PendingReward {
            uint32_t itemID;
            uint16_t quantity;
            std::function<void(Core::ItemOperationResult)> completed;
        };
        std::array<std::unordered_map<uint64_t, std::vector<PendingReward>>, SHARD_SIZE> pendingRewards;
        std::array<std::unordered_map<uint64_t, std::vector<std::function<void(Core::EquipmentStateResult)>>>, SHARD_SIZE> pendingEquipmentLoads;
        Core::ItemOperationResult ChangeItemLocked(uint16_t shardIndex, Key key, uint32_t itemID, int32_t quantity);
        bool AppendInventoryWal(uint64_t characterID, InventoryData& image);
        void CommitInventoryLocked(CacheShard<Key, Result, KeyHash>& shard, const Key& key, Result& entry, InventoryData& image);
        void CompleteLoad(uint16_t shardIndex, Key key, const Result* loaded);
        InventoryRead GetOrLoad(uint16_t shardIndex, const Key& key);
        CACHE_STATUS LoadFromDB(uint16_t shardIndex, const Key& key);
        CACHE_STATUS StartLoad(uint16_t shardIndex, const Key& key);
        static Core::EquipmentStateResult EquipmentOf(const InventoryData& inventory);
    public:
        CacheStorageInventory(IDBWorker<DBConnectionGame>& worker, Core::ICachedClock& clock, const Core::IItemData& items)
            : CacheStorage<InventoryKey, InventoryCacheItem, InventoryKeyHash>(worker, clock), items(items) {}
        void SetWalFn(std::function<uint64_t(uint64_t, const InventoryData&)> f) {
            m_walFn = std::move(f);
        }
        bool RestoreEntry(uint64_t characterID, InventoryData& rec);

        Core::EquipmentStateResult GetEquipmentState(uint64_t characterID) override;
        Core::EquipmentStateResult EquipItem(uint64_t characterID, uint8_t slot, uint32_t itemID) override;
        void LoadEquipmentState(uint64_t characterID, std::function<void(Core::EquipmentStateResult)> completed) override;
        Core::ItemOperationResult ConsumeItem(uint64_t characterID, uint32_t itemID) override;
        void GrantItem(uint64_t characterID, uint32_t itemID, uint16_t quantity, std::function<void(Core::ItemOperationResult)> completed) override;
        InventoryRead Getter(uint64_t characterID);
        InventoryChange PartialUpdate(uint64_t characterID, uint32_t itemID, uint8_t op, int32_t change);
        std::unique_ptr<FlushCommand> GetFlushCommand(Key key, Result result) const;
        CACHE_STATUS DeliverItem(uint64_t characterID, uint64_t event_id, uint32_t itemID, uint32_t quantity);
        bool AdvanceInboxHead(uint16_t shardIndex, Key key, uint8_t snapshotHead, uint8_t claimedCnt);
        std::string ResultToString(const InventoryKey& key, const InventoryCacheItem& result) override {
            std::ostringstream oss;
            oss << "char_id: " << key.characterID << ", inventory_hex: ";
            const std::byte* raw = reinterpret_cast<const std::byte*>(&result.data);
            for (size_t i = 0; i < sizeof(InventoryData); i++)
                oss << std::hex << std::setw(2) << std::setfill('0') << std::to_integer<int>(raw[i]);
            return oss.str();
        }
    };
}

module;
#include <cstdint>
#include <vector>
#include <utility>
#include <optional>

export module Core.World.ZoneState;
import Core.Initializer.Declaration;

export import Core.World.Character.CharacterState;
export import Core.World.Character.CharacterLifecycle;
export import Core.World.Session.ZoneTransfer;
export import Core.World.Cell;
export import Core.World.Storage.ZoneCharacterStorage;
export import Core.World.Storage.ZoneMonsterStorage;
export import Core.World.Character.ZoneMovementProcessor;
export import Core.World.Character.ZoneSkillProcessor;
export import Core.World.Monster.ZoneMonsterController;
export import Core.World.Snapshot.ZoneSnapshotPublisher;
export import Core.World.Character.CharacterEquipmentProcessor;
export import Core.World.Character.ItemUseProcessor;
export import Core.World.Character.CharacterParryProcessor;
export import Core.World.Snapshot.CharacterDeltaTracker;
export import Core.World.Snapshot.MonsterDeltaTracker;
export import Core.World.WorldConfig;
export import Core.Packet.PacketConfig;
export import Core.Packet.PacketTypes;
export import Core.World.Interface.ISessionSnapshotReader;
export import Core.LoggerGlobal;
import Core.World.Snapshot.BroadcastThreadPool;
import Core.Packet.PacketWriter;
import Core.World.Interface.IZoneTransfer;
import Core.Cache.CacheCommandSender;
import Core.Response.Interface.IServerResponseQueue;
import Core.Interface.IInventoryOperations;
import Core.World.Interface.ICheatReporter;
import Core.World.Interface.ISessionZoneTransfer;
import Core.CorePerfCollector;
import Core.World.Session.ZoneChangeResult;

export namespace Core {
    // Friend classes below are defined outside this module and stay attached to the global module.
    extern "C++" class MonsterBehaviorFixture;

    // Mutable state belongs to the Zone worker; cross-thread readers use published snapshots.
    // Construction and destruction occur outside the worker lifetime.
    class ZoneState {
        const uint16_t m_zoneID;
        ZoneArea m_area;
        ZoneCells m_cells;
        ZoneCharacterStorage m_characters{m_cells, m_area};
        ZoneMonsterStorage m_monsters{m_cells, m_area};
        CharacterDeltaTracker m_characterDeltas{m_cells, m_characters};
        MonsterDeltaTracker m_monsterDeltas{m_cells, m_monsters};
        std::vector<std::pair<uint64_t, uint16_t>> m_cheatList;     // Cheat 탐지해서 배치처리하는 용도, stack

        CharacterLifecycle m_lifecycle{m_area, m_cells, m_characters, m_zoneID};
        ZoneSkillProcessor m_skills{m_area, m_cells, m_characters, m_monsters, m_cheatList, m_zoneID};
        ZoneMonsterController m_monsterController{m_area, m_cells, m_characters, m_monsters, m_skills, m_monsterDeltas, m_zoneID};
        ZoneMovementProcessor m_movement{m_area, m_characters, m_cheatList};
        ZoneSnapshotPublisher m_snapshots{m_cells, m_characters, m_monsters, m_characterDeltas, m_monsterDeltas,
            m_lifecycle, m_zoneID};
        CharacterEquipmentProcessor m_equipment{m_characters};
        ItemUseProcessor m_itemUse{m_characters};
        CharacterParryProcessor m_parry{m_characters, m_cells};

        inline static ICheatReporter* cheatReporter = nullptr;
        static void Initialize(BroadcastThreadPool* b, PacketWriter* p, ICheatReporter& cheats, ISessionZoneTransfer& transfers, CorePerfCollector* pc, const CacheCommandSender& commands,
            IServerResponseQueue& responseQueue, IInventoryOperations* items = nullptr) {
            ZoneSnapshotPublisher::Initialize(b, p, pc);
            cheatReporter = &cheats;
            CharacterLifecycle::Initialize(transfers);
            ZoneSkillProcessor::Initialize(commands, responseQueue, p, pc);
            ItemUseProcessor::Initialize(items);
            CharacterEquipmentProcessor::Initialize(items);
        }
        static bool IsReady() {
            if (!ZoneSnapshotPublisher::IsReady())
                return false;
            if (cheatReporter == nullptr) {
                sysLogger->LogError("ZoneState", "cheat reporter not initialized", {{"func", __func__}});
                return false;
            }
            if (!CharacterLifecycle::IsReady()) {
                sysLogger->LogError("ZoneState", "session zone transfer not initialized", {{"func", __func__}});
                return false;
            }
            if (!ZoneSkillProcessor::IsReady())
                return false;
            return true;
        }

        CharacterState* FindCharacter(uint64_t sessionID) {
            return m_characters.Find(sessionID);
        }
        void ApplySkillAndAddToDirtyList(uint64_t sessionID, uint8_t skillSlot, float aimAngle);
        void FlushCheat();

        friend class Initializer;
        friend class MonsterBehaviorFixture;

      public:
        enum class TickSnapshot {
            None,
            Delta,
            Full
        };

        enum class RespawnResult {
            TransferStarted,   // Transfer accepted; arrival is still pending.
            RespawnedInTown,   // Restored or replay verified; session completion is still required.
            Failed
        };

        void BeginTick();
        void EndTick();
        void Publish(TickSnapshot kind);

        explicit ZoneState(uint16_t zone) : m_zoneID(zone) {
            m_cheatList.reserve(MAX_ZONE_CAPACITY);

            ZoneInit(m_area, m_zoneID);
            CellInit(m_cells, m_area);
        }
        ZoneState(const ZoneState&) = delete;
        ZoneState& operator=(const ZoneState&) = delete;
        ZoneState(ZoneState&&) = delete;
        ZoneState& operator=(ZoneState&&) = delete;
        ~ZoneState() = default;
        uint16_t GetZoneID() const { return m_zoneID; }

        void ApplyAction(uint64_t sessionID, const ActionRequestBody& action, IZoneTransfer& zoneTransfer);
        ParryResponseBody Parry(uint64_t sessionID, const ParryRequestBody& request) { return m_parry.Process(sessionID, request); }
        bool AdmitLobbyCharacter(uint64_t sessionID, CharacterState incoming, ZoneChangeResult& result) {
            return m_lifecycle.AdmitLobbyCharacter(sessionID, std::move(incoming), result);
        }
        // result is valid only for RespawnedInTown.
        RespawnResult Respawn(uint64_t sessionID, uint64_t characterID, uint64_t ownershipEpoch, bool replay, IZoneTransfer& zoneTransfer, ZoneChangeResult& result);
        bool TryResolveZoneTransfer(const ZoneTransfer& transfer, bool returning, ZoneChangeResult& result) {
            return m_lifecycle.TryResolveZoneTransfer(transfer, returning, result);
        }
        void CommitZoneArrival(uint64_t sessionID, uint32_t profileID, uint32_t profileVersion, bool replayAction, uint8_t skillSlot, float aimAngle);
        void UpdateProfileVersion(uint64_t sessionID, uint32_t profileID, uint32_t version) {
            m_lifecycle.UpdateProfileVersion(sessionID, profileID, version);
        }
        bool DescribeZoneChange(uint64_t sessionID, uint64_t chatID, uint64_t ownershipEpoch, ZoneChangeResult& result) {
            return m_lifecycle.DescribeZoneChange(sessionID, chatID, ownershipEpoch, result);
        }
        bool EnqueueBootstrap(uint64_t sessionID, uint64_t ownershipEpoch, uint64_t bootstrapID) {
            return m_snapshots.EnqueueBootstrap(sessionID, ownershipEpoch, bootstrapID);
        }

        std::optional<ItemUseResponseBody> UseItem(uint64_t sessionID, const ItemUseRequestBody& request) { return m_itemUse.Process(sessionID, request); }
        std::optional<EquipmentResponseBody> Equipment(uint64_t sessionID, uint64_t requestID, uint64_t ownershipEpoch,
            bool write, uint8_t slot, uint32_t itemID) {
            return m_equipment.Process(sessionID, requestID, ownershipEpoch, write, slot, itemID);
        }
        bool TakeCharacter(CharacterState& out) { return m_lifecycle.TakeCharacter(out); }
        void InitializeMonster() { m_monsterController.InitializeMonster(); }
        bool EmigrateChar(uint64_t sessionID, CharacterState& out) { return m_lifecycle.EmigrateChar(sessionID, out); }
        SessionSnapshotView ReadSessionSnapshot() { return m_snapshots.ReadSessionSnapshot(); }
    };
}

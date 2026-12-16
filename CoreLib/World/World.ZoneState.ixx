module;
#include <cstdint>

export module Core.World.ZoneState;
import <vector>;
import <utility>;
import <optional>;

import Core.Data;
import Core.World.Character.State;
import Core.World.Character.Lifecycle;
import Core.World.Session.ZoneTransfer;
import Core.World.Cell;
import Core.World.Storage.Character;
import Core.World.Storage.Monster;
import Core.World.Character.Movement;
import Core.World.Character.Skill;
import Core.World.Monster.Controller;
import Core.World.Snapshot.Publisher;
import Core.World.Character.Equipment.Processor;
import Core.World.Character.ItemUse;
import Core.World.Character.Parry;
import Core.World.Snapshot.CharacterDelta;
import Core.World.Snapshot.MonsterDelta;
import Core.Packet.Config;
import Core.Packet.Types;
import Core.World.Runtime.EventRouter.ISessionSnapshotReader;
import Core.World.Snapshot.BroadcastThreadPool;
import Core.World.Config;
import Core.Packet.Writer;
import Core.World.Runtime.EventRouter.IZoneTransfer;
import Core.Cache.CommandSender;
import Core.Response.Worker;
import Core.Interface.IInventoryOperations;
import Core.World.Session.Manager.ICheatReporter;
import Core.World.Session.Manager.ISessionZoneTransfer;
import Core.PerfCollector;
import Core.World.Session.ZoneChangeResult;

export namespace Core {
    struct ZoneStateDependencies {
        BroadcastThreadPool& broadcast;
        PacketWriter& writer;
        ICheatReporter& cheatReporter;
        ISessionZoneTransfer& sessionTransfers;
        CorePerfCollector& perfCollector;
        const CacheCommandSender& cacheCommands;
        ServerResponseWorker& responses;
        IInventoryOperations* const inventory;
        const Data::GameData& data;
    };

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

        CharacterLifecycle m_lifecycle;
        ZoneSkillProcessor m_skills;
        ZoneMonsterController m_monsterController;
        ZoneMovementProcessor m_movement{m_area, m_characters, m_cheatList};
        ZoneSnapshotPublisher m_snapshots;
        CharacterEquipmentProcessor m_equipment;
        ItemUseProcessor m_itemUse;
        CharacterParryProcessor m_parry{m_characters, m_cells};
        ICheatReporter& cheatReporter;

        CharacterState* FindCharacter(uint64_t sessionID) {
            return m_characters.Find(sessionID);
        }
        void ApplySkillAndAddToDirtyList(uint64_t sessionID, uint8_t skillSlot, float aimAngle);
        void FlushCheat();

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

        ZoneState(uint16_t zoneID, const ZoneStateDependencies& deps)
            : m_zoneID(zoneID)
            , m_lifecycle(m_area, m_cells, m_characters, m_zoneID, deps.sessionTransfers)
            , m_skills(m_area, m_cells, m_characters, m_monsters, m_cheatList, m_zoneID,
                deps.cacheCommands, deps.responses, deps.writer, deps.perfCollector,
                deps.data.skills, deps.data.growth, deps.data.items)
            , m_monsterController(m_area, m_cells, m_characters, m_monsters, m_skills, m_monsterDeltas, m_zoneID,
                deps.data.hunting, deps.data.skills)
            , m_snapshots(m_cells, m_characters, m_monsters, m_characterDeltas, m_monsterDeltas,
                m_lifecycle, m_zoneID, deps.broadcast, deps.writer, deps.perfCollector)
            , m_equipment(m_characters, deps.inventory, deps.data.items)
            , m_itemUse(m_characters, deps.inventory, deps.data.items)
            , cheatReporter(deps.cheatReporter) {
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

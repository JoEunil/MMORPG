#pragma once

#include <cstdint>
#include <vector>
#include <utility>
#include <optional>

#include "CharacterState.h"
#include "CharacterLifecycle.h"
#include "ZoneTransfer.h"
#include "Cell.h"
#include "ZoneCharacterStorage.h"
#include "ZoneMonsterStorage.h"
#include "ZoneMovementProcessor.h"
#include "ZoneSkillProcessor.h"
#include "ZoneMonsterController.h"
#include "ZoneSnapshotPublisher.h"
#include "CharacterEquipmentProcessor.h"
#include "ItemUseProcessor.h"
#include "CharacterParryProcessor.h"
#include "CharacterDeltaTracker.h"
#include "MonsterDeltaTracker.h"
#include "WorldConfig.h"
#include "../Packet/PacketConfig.h"
#include "../Packet/PacketTypes.h"
#include "Interface/ISessionSnapshotReader.h"
#include <CoreLib/LoggerGlobal.h>

namespace Core {
    class BroadcastThreadPool;
    class PacketWriter;
    class IZoneTransfer;
    class CacheCommandSender;
    class IServerResponseQueue;
    class IInventoryOperations;
    class ICheatReporter;
    class ISessionZoneTransfer;
    class CorePerfCollector;
    struct ItemUseRequestBody;
    struct ItemUseResponseBody;
    struct EquipmentResponseBody;
    struct ActionRequestBody;
    struct ParryRequestBody;
    struct ParryResponseBody;
    struct ZoneChangeResult;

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
            m_lifecycle.GetGeneration(), m_zoneID};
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
                sysLogger->LogError("zone state", "cheat reporter not initialized");
                return false;
            }
            if (!CharacterLifecycle::IsReady()) {
                sysLogger->LogError("zone state", "session zone transfer not initialized");
                return false;
            }
            if (!ZoneSkillProcessor::IsReady())
                return false;
            return true;
        }

        CharacterState* FindCharacter(uint64_t sessionID) {
            return m_characters.Find(sessionID);
        }
        void ApplySkillAndMarkDirty(uint64_t sessionID, uint8_t skillSlot, float aimAngle);

        friend class Initializer;
        friend class ZoneBenchmarkAccess;
        friend class MonsterBehaviorFixture;

      public:
        explicit ZoneState(uint16_t zone) : m_zoneID(zone) {
            m_cheatList.reserve(MAX_ZONE_CAPACITY);

            ZoneInit(m_area, m_zoneID);
            CellInit(m_cells, m_area);
            InitAOI();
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
        bool DescribeOrRespawnInTown(uint64_t sessionID, uint64_t characterID, bool replay, ZoneChangeResult& result) {
            return m_lifecycle.DescribeOrRespawnInTown(sessionID, characterID, replay, result);
        }
        bool StartRespawnTransfer(uint64_t sessionID, uint64_t characterID, uint64_t ownershipEpoch, IZoneTransfer& zoneTransfer) {
            return m_lifecycle.StartRespawnTransfer(sessionID, characterID, ownershipEpoch, zoneTransfer);
        }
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
        void DeltaSnapshot() { m_snapshots.DeltaSnapshot(); }
        void DeltaSnapshotMonster() { m_snapshots.DeltaSnapshotMonster(); }
        void FullSnapshot() { m_snapshots.FullSnapshot(); }
        void FullSnapshotMonster() { m_snapshots.FullSnapshotMonster(); }
        void ActionSnapshot() { m_snapshots.ActionSnapshot(); }
        void ReplenishMoveBudget() { m_movement.ReplenishMoveBudget(); }
        void FlushCheat();
        void UpdateMonster() { m_monsterController.UpdateMonster(); }
        void SkillCoolDown() { m_skills.SkillCoolDown(); }
        void ApplySkill() { m_skills.ApplySkill(); }
        uint32_t GetUserCnt() const { return m_snapshots.GetUserCnt(); }
    };
}

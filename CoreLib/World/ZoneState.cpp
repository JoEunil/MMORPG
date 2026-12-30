module;
#include <cstdint>

module Core.World.ZoneState;
import <chrono>;
import <limits>;
import <memory>;
import <utility>;

import Core.Packet.Types;
import Core.World.Config;
import Core.World.Session.Manager.ICheatReporter;
import Core.World.Runtime.EventRouter.IZoneTransfer;

namespace Core {
    void ZoneState::BeginTick() {
        m_skills.AdvanceTimers();
        m_movement.ReplenishMoveBudget();
    }

    void ZoneState::EndTick() {
        m_skills.ApplySkill();
        m_monsterController.UpdateMonster();
        FlushCheat();
    }

    void ZoneState::Publish(TickSnapshot kind) {
        switch (kind) {
        case TickSnapshot::Full:
            m_snapshots.FullSnapshot();
            m_snapshots.FullSnapshotMonster();
            m_snapshots.ActionSnapshot();
            break;
        case TickSnapshot::Delta:
            m_snapshots.DeltaSnapshot();
            m_snapshots.DeltaSnapshotMonster();
            m_snapshots.ActionSnapshot();
            break;
        case TickSnapshot::None:
            break;
        }  
    }

    ZoneState::RespawnResult ZoneState::Respawn(uint64_t sessionID, uint64_t characterID, uint64_t ownershipEpoch,
        IZoneTransfer& zoneTransfer, ZoneChangeResult& result) {
        if (m_zoneID != TOWN_ZONE_ID)
            return m_lifecycle.StartRespawnTransfer(sessionID, characterID, ownershipEpoch, zoneTransfer)
                ? RespawnResult::TransferStarted : RespawnResult::Failed;
        return m_lifecycle.RespawnInTown(sessionID, characterID, result)
            ? RespawnResult::RespawnedInTown : RespawnResult::Failed;
    }

    void ZoneState::ApplyAction(uint64_t sessionID, const ActionRequestBody& action, IZoneTransfer& zoneTransfer) {
        auto* member = FindCharacter(sessionID);
        if (!member)
            return;
        const auto& character = *member;
        const float previousX = character.x;
        const float previousY = character.y;
        const float previousBudget = character.moveBudget;
        const uint8_t previousDir = character.dir;
        const uint32_t previousDirty = character.dirtyBit;

        m_movement.Move(sessionID, action.dir, action.x, action.y);
        const uint16_t destination =
            action.ownershipEpoch == std::numeric_limits<uint64_t>::max() ? uint16_t{0} : zoneTransfer.FindDestination(m_zoneID, character.x, character.y);
        if (destination != 0) {
            const float x = character.x, y = character.y, moveBudget = character.moveBudget;
            const uint8_t dir = character.dir;
            m_movement.RestoreMovement(sessionID, previousX, previousY, previousDir, previousBudget, previousDirty);

            auto transfer = std::make_shared<ZoneTransfer>();
            transfer->character = character;
            transfer->sourceZoneID = m_zoneID;
            transfer->ownershipEpoch = action.ownershipEpoch;
            transfer->x = x;
            transfer->y = y;
            transfer->moveBudget = moveBudget;
            transfer->dir = dir;
            // 정책: 경계를 넘는 요청의 스킬 입력은 버린다. 도착한 Zone에서는 다음 입력부터 처리한다.
            m_lifecycle.TryStartZoneTransfer(destination, transfer, zoneTransfer);
            return;
        }

        ApplySkillAndAddToDirtyList(sessionID, action.skillSlot, action.aimAngle);
    }

    void ZoneState::ApplySkillAndAddToDirtyList(uint64_t sessionID, uint8_t skillSlot, float aimAngle) {
        m_skills.Skill(sessionID, skillSlot, aimAngle);
        auto* found = FindCharacter(sessionID);
        if (!found) {
            return;
        }
        auto& character = *found;
        m_characters.AddToDirtyList(character);
    }

    void ZoneState::FlushCheat() {
        const auto timePoint = std::chrono::steady_clock::now();
        for (auto [session, cheat] : m_cheatList)
            cheatReporter.Cheat(session, cheat, timePoint);
        m_cheatList.clear();
    }
}

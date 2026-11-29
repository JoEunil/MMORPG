#include "pch.h"
#include "ZoneState.h"
#include "../Packet/PacketTypes.h"
#include "WorldMap.h"
#include "../LoggerGlobal.h"
#include <utility>
#include <type_traits>

namespace Core {
    uint32_t ZoneState::ImmigrateChar(uint64_t sessionID, const CharacterState& state) {
        return m_lifecycle.ImmigrateChar(sessionID, state);
    }

    bool ZoneState::AdmitLobbyCharacter(uint64_t sessionID, CharacterState incoming, ZoneChangeResult& result) {
        return m_lifecycle.AdmitLobbyCharacter(sessionID, std::move(incoming), result);
    }

    bool ZoneState::DescribeOrRespawnInTown(uint64_t sessionID, uint64_t characterID, bool replay, ZoneChangeResult& result) {
        return m_lifecycle.DescribeOrRespawnInTown(sessionID, characterID, replay, result);
    }

    bool ZoneState::StartRespawnTransfer(uint64_t sessionID, uint64_t characterID, uint64_t ownershipEpoch, IZoneTransfer& zoneTransfer) {
        return m_lifecycle.StartRespawnTransfer(sessionID, characterID, ownershipEpoch, zoneTransfer);
    }

    bool ZoneState::TryStartZoneTransfer(uint16_t destination, const std::shared_ptr<ZoneTransfer>& transfer, IZoneTransfer& zoneTransfer) {
        return m_lifecycle.TryStartZoneTransfer(destination, transfer, zoneTransfer);
    }

    bool ZoneState::TryResolveZoneTransfer(const ZoneTransfer& transfer, bool returning, ZoneChangeResult& result) {
        return m_lifecycle.TryResolveZoneTransfer(transfer, returning, result);
    }

    void ZoneState::RestoreMovement(uint64_t sessionID, float x, float y, uint8_t dir, float moveBudget, uint32_t dirtyBit) {
        m_movement.RestoreMovement(sessionID, x, y, dir, moveBudget, dirtyBit);
    }

    bool ZoneState::EmigrateChar(uint64_t sessionID, CharacterState& out) {
        return m_lifecycle.EmigrateChar(sessionID, out);
    }

    void ZoneState::UpdateProfileVersion(uint64_t sessionID, uint32_t profileID, uint32_t version) {
        auto* found = FindCharacter(sessionID);
        if (!found)
            return;
        auto& character = *found;
        if (!character.UpdateProfileVersion(profileID, version))
            return;
        character.dirtyBit |= 0x200;
        m_cells[character.cellY][character.cellX].dirtyChar.push_back(character.zoneInternalID);
    }

    void ZoneState::FlushCheat() {
        const auto timePoint = std::chrono::steady_clock::now();
        for (auto [session, cheat] : m_cheatList)
            cheatReporter->Cheat(session, cheat, timePoint);
        m_cheatList.clear();
    }

    bool ZoneState::DescribeZoneChange(uint64_t sessionID, uint64_t chatID, uint64_t ownershipEpoch, ZoneChangeResult& result) {
        return m_lifecycle.DescribeZoneChange(sessionID, chatID, ownershipEpoch, result);
    }

    bool ZoneState::TakeCharacter(CharacterState& out) {
        return m_lifecycle.TakeCharacter(out);
    }
}

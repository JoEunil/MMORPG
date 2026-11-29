#include "pch.h"
#include "ZoneState.h"
#include "ZoneCharacterLifecycle.h"
#include "../Packet/PacketTypes.h"
#include "WorldMap.h"
#include "SessionManager.h"
#include "../LoggerGlobal.h"
#include <utility>
#include <type_traits>

namespace Core {
    uint32_t ZoneState::ImmigrateChar(uint64_t sessionID, const CharacterState& state) {
        return CharacterLifecycle(*this).ImmigrateChar(sessionID, state);
    }

    bool ZoneState::AdmitLobbyCharacter(uint64_t sessionID, CharacterState incoming, ZoneChangeResult& result) {
        return CharacterLifecycle(*this).AdmitLobbyCharacter(sessionID, std::move(incoming), result);
    }

    bool ZoneState::DescribeOrRespawnInTown(uint64_t sessionID, uint64_t characterID, bool replay, ZoneChangeResult& result) {
        return CharacterLifecycle(*this).DescribeOrRespawnInTown(sessionID, characterID, replay, result);
    }

    bool ZoneState::StartRespawnTransfer(uint64_t sessionID, uint64_t characterID, uint64_t ownershipEpoch, IZoneTransfer& zoneTransfer) {
        return CharacterLifecycle(*this).StartRespawnTransfer(sessionID, characterID, ownershipEpoch, zoneTransfer);
    }

    bool ZoneState::TryStartZoneTransfer(uint16_t destination, const std::shared_ptr<ZoneTransfer>& transfer, IZoneTransfer& zoneTransfer) {
        return CharacterLifecycle(*this).TryStartZoneTransfer(destination, transfer, zoneTransfer);
    }

    bool ZoneState::TryResolveZoneTransfer(const ZoneTransfer& transfer, bool returning, ZoneChangeResult& result) {
        return CharacterLifecycle(*this).TryResolveZoneTransfer(transfer, returning, result);
    }

    void ZoneState::RestoreMovement(uint64_t sessionID, float x, float y, uint8_t dir, float moveBudget, uint32_t dirtyBit) {
        auto* found = FindCharacter(sessionID);
        if (!found)
            return;
        auto& character = *found;
        if (character.x != x || character.y != y) {
            m_characters.RemoveFromCell(character);
            character.x = x;
            character.y = y;
            auto [cellX, cellY] = GetCell(x, y, m_area);
            m_characters.AddToCell(character, static_cast<uint8_t>(cellX), static_cast<uint8_t>(cellY));
        }
        character.dir = dir;
        character.moveBudget = moveBudget;
        character.dirtyBit = dirtyBit;
    }

    bool ZoneState::EmigrateChar(uint64_t sessionID, CharacterState& out) {
        return CharacterLifecycle(*this).EmigrateChar(sessionID, out);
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
            sessionManager->Cheat(session, cheat, timePoint);
        m_cheatList.clear();
    }

    bool ZoneState::DescribeZoneChange(uint64_t sessionID, uint64_t chatID, uint64_t ownershipEpoch, ZoneChangeResult& result) {
        return CharacterLifecycle(*this).DescribeZoneChange(sessionID, chatID, ownershipEpoch, result);
    }

    bool ZoneState::TakeCharacter(CharacterState& out) {
        return CharacterLifecycle(*this).TakeCharacter(out);
    }
}

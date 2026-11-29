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
    void ZoneState::RemoveFromCell(CharacterState& character) {
        const auto movedSession = m_cells[character.cellY][character.cellX].RemoveCharacter(character.cellIdx);
        if (movedSession)
            m_chars[m_sessionToIndex.at(*movedSession)].cellIdx = character.cellIdx;
    }

    void ZoneState::AddToCell(CharacterState& character, uint8_t x, uint8_t y) {
        character.cellIdx = m_cells[y][x].AddCharacter(character.sessionID);
        character.cellX = x;
        character.cellY = y;
    }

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

    bool ZoneState::RegisterCharacter(CharacterState&& incoming) {
        static_assert(std::is_nothrow_move_constructible_v<CharacterState>);
        if (m_chars.size() >= MAX_ZONE_CAPACITY)
            return false;

        const auto sessionID = incoming.sessionID;
        const auto id = incoming.zoneInternalID;
        const auto index = static_cast<uint16_t>(m_chars.size());
        const auto [x, y] = GetCell(incoming.x, incoming.y, m_area);
        auto& cellSessions = m_cells[y][x].charSessions;
        cellSessions.reserve(cellSessions.size() + 1);
        const auto [sessionEntry, inserted] = m_sessionToIndex.emplace(sessionID, index);
        if (!inserted)
            return false;

        struct SessionIndexRollback {
            decltype(m_sessionToIndex)& sessionIndex;
            decltype(m_sessionToIndex)::iterator entry;
            bool committed = false;

            ~SessionIndexRollback() {
                if (!committed)
                    sessionIndex.erase(entry);
            }
        } rollback{m_sessionToIndex, sessionEntry};

        if (!m_InternalIDToIndex.emplace(id, index).second)
            return false;
        m_chars.push_back(std::move(incoming));
        AddToCell(m_chars.back(), x, y);
        rollback.committed = true;
        return true;
    }

    void ZoneState::ClearCharacterEffects(uint64_t sessionID, uint32_t id) {
        // Old casts must not find the same session again after a quick return.
        for (auto& row : m_cells) {
            for (auto& cell : row) {
                cell.ClearCharacterEffects(sessionID, id);
            }
        }
    }

    void ZoneState::RemoveCharacter(uint64_t sessionID) {
        auto it = m_sessionToIndex.find(sessionID);
        auto& character = m_chars[it->second];
        const uint32_t id = character.zoneInternalID;
        RemoveFromCell(character);
        ClearCharacterEffects(sessionID, id);
        const auto index = it->second;
        if (index != m_chars.size() - 1) {
            m_chars[index] = std::move(m_chars.back());
            m_sessionToIndex.at(m_chars[index].sessionID) = index;
            m_InternalIDToIndex.at(m_chars[index].zoneInternalID) = index;
        }
        m_chars.pop_back();
        m_sessionToIndex.erase(it);
        m_InternalIDToIndex.erase(id);
    }

    void ZoneState::RestoreMovement(uint64_t sessionID, float x, float y, uint8_t dir, float moveBudget, uint32_t dirtyBit) {
        auto* found = FindCharacter(sessionID);
        if (!found)
            return;
        auto& character = *found;
        if (character.x != x || character.y != y) {
            RemoveFromCell(character);
            character.x = x;
            character.y = y;
            auto [cellX, cellY] = GetCell(x, y, m_area);
            AddToCell(character, static_cast<uint8_t>(cellX), static_cast<uint8_t>(cellY));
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

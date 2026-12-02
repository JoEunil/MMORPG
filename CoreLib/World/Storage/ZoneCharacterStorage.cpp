#include "pch.h"
#include "ZoneCharacterStorage.h"
#include <type_traits>
#include <utility>

namespace Core {
    ZoneCharacterStorage::ZoneCharacterStorage(ZoneCells& cells, const ZoneArea& area)
        : m_cells(cells), m_area(area) {
        m_chars.reserve(MAX_ZONE_CAPACITY);
        m_sessionToIndex.reserve(MAX_ZONE_CAPACITY);
        m_InternalIDToIndex.reserve(MAX_ZONE_CAPACITY);
    }

    void ZoneCharacterStorage::RemoveFromCell(CharacterState& character) {
        const auto movedSession = m_cells[character.cellY][character.cellX].RemoveCharacter(character.cellIdx);
        if (movedSession)
            m_chars[m_sessionToIndex.at(*movedSession)].cellIdx = character.cellIdx;
    }

    void ZoneCharacterStorage::AddToCell(CharacterState& character, uint8_t x, uint8_t y) {
        character.cellIdx = m_cells[y][x].AddCharacter(character.sessionID);
        character.cellX = x;
        character.cellY = y;
    }

    void ZoneCharacterStorage::AddToDirtyList(const CharacterState& character) {
        m_cells[character.cellY][character.cellX].dirtyChar.push_back(character.zoneInternalID);
    }

    bool ZoneCharacterStorage::Register(CharacterState&& incoming) {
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
        } rollback{.sessionIndex = m_sessionToIndex, .entry = sessionEntry};

        if (!m_InternalIDToIndex.emplace(id, index).second)
            return false;
        m_chars.push_back(std::move(incoming));
        AddToCell(m_chars.back(), x, y);
        rollback.committed = true;
        return true;
    }

    void ZoneCharacterStorage::ClearEffects(uint64_t sessionID, uint32_t id) {
        // Old casts must not find the same session again after a quick return.
        for (auto& row : m_cells) {
            for (auto& cell : row) {
                cell.ClearCharacterEffects(sessionID, id);
            }
        }
    }

    void ZoneCharacterStorage::Remove(uint64_t sessionID) {
        auto it = m_sessionToIndex.find(sessionID);
        auto& character = m_chars[it->second];
        const uint32_t id = character.zoneInternalID;
        RemoveFromCell(character);
        ClearEffects(sessionID, id);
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

    CharacterState* ZoneCharacterStorage::Find(uint64_t sessionID) {
        const auto found = m_sessionToIndex.find(sessionID);
        return found == m_sessionToIndex.end() ? nullptr : &m_chars[found->second];
    }

    const CharacterState* ZoneCharacterStorage::Find(uint64_t sessionID) const {
        const auto found = m_sessionToIndex.find(sessionID);
        return found == m_sessionToIndex.end() ? nullptr : &m_chars[found->second];
    }

    CharacterState* ZoneCharacterStorage::FindByInternalID(uint32_t id) {
        const auto found = m_InternalIDToIndex.find(id);
        return found == m_InternalIDToIndex.end() ? nullptr : &m_chars[found->second];
    }

    const CharacterState* ZoneCharacterStorage::FindByInternalID(uint32_t id) const {
        const auto found = m_InternalIDToIndex.find(id);
        return found == m_InternalIDToIndex.end() ? nullptr : &m_chars[found->second];
    }
}

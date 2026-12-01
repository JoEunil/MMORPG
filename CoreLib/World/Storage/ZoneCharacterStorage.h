#pragma once

#include "../Cell.h"
#include "../Character/CharacterState.h"
#include <span>
#include <unordered_map>
#include <vector>

namespace Core {
    using ZoneCells = std::array<std::array<Cell, CELLS_X>, CELLS_Y>;

    class ZoneCharacterStorage {
        friend class MonsterBehaviorFixture;
        ZoneCells& m_cells;
        const ZoneArea& m_area;
        std::vector<CharacterState> m_chars;
        std::unordered_map<uint64_t, uint16_t> m_sessionToIndex;
        std::unordered_map<uint32_t, uint16_t> m_InternalIDToIndex;

    public:
        ZoneCharacterStorage(ZoneCells& cells, const ZoneArea& area);

        bool Register(CharacterState&& incoming);
        void Remove(uint64_t sessionID);
        void RemoveFromCell(CharacterState& character);
        void AddToCell(CharacterState& character, uint8_t x, uint8_t y);
        void ClearEffects(uint64_t sessionID, uint32_t internalID);
        void AddToDirtyList(const CharacterState& character);

        CharacterState& AtSession(uint64_t sessionID) { return m_chars[m_sessionToIndex.at(sessionID)]; }
        const CharacterState& AtSession(uint64_t sessionID) const { return m_chars[m_sessionToIndex.at(sessionID)]; }
        CharacterState* Find(uint64_t sessionID);
        const CharacterState* Find(uint64_t sessionID) const;
        CharacterState* FindByInternalID(uint32_t id);
        const CharacterState* FindByInternalID(uint32_t id) const;
        bool ContainsSession(uint64_t sessionID) const { return m_sessionToIndex.contains(sessionID); }
        bool ContainsInternalID(uint32_t id) const { return m_InternalIDToIndex.contains(id); }
        size_t Size() const { return m_chars.size(); }
        bool Empty() const { return m_chars.empty(); }
        CharacterState& Last() { return m_chars.back(); }
        const CharacterState& Last() const { return m_chars.back(); }
        std::span<CharacterState> All() { return m_chars; }
        std::span<const CharacterState> All() const { return m_chars; }
    };
}

#pragma once

#include "ZoneCharacterStorage.h"
#include "../Monster/MonsterState.h"
#include <span>
#include <vector>

namespace Core {
    class ZoneMonsterStorage {
        ZoneCells& m_cells;
        const ZoneArea& m_area;
        // Monster IDs remain vector indices; dead monsters are retained for respawn.
        std::vector<MonsterState> m_monsters;

    public:
        ZoneMonsterStorage(ZoneCells& cells, const ZoneArea& area);

        MonsterState& Emplace() { return m_monsters.emplace_back(); }
        void LinkToCell(uint16_t index);
        bool SetPosition(MonsterState& monster, float x, float y);
        MonsterState& At(size_t index) { return m_monsters[index]; }
        const MonsterState& At(size_t index) const { return m_monsters[index]; }
        size_t Size() const { return m_monsters.size(); }
        std::span<MonsterState> All() { return m_monsters; }
        std::span<const MonsterState> All() const { return m_monsters; }
    };
}

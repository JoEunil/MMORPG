module;
#include <span>
#include <vector>

export module Core.World.Storage.ZoneMonsterStorage;

import Core.World.Storage.ZoneCharacterStorage;
import Core.World.Monster.MonsterState;
import Core.World.Cell;

export namespace Core {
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
        size_t Size() const { return m_monsters.size(); }
        std::span<MonsterState> All() { return m_monsters; }
    };
}

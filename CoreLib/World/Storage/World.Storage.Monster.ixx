module;

export module Core.World.Storage.Monster;
import <span>;
import <vector>;

import Core.World.Storage.Character;
import Core.World.Monster.State;
import Core.World.Cell;

export namespace Core {
    class ZoneMonsterStorage {
    public:
        ZoneMonsterStorage(ZoneCells& cells, const ZoneArea& area);

        MonsterState& Emplace() { return m_monsters.emplace_back(); }
        void LinkToCell(uint16_t index);
        bool SetPosition(MonsterState& monster, float x, float y);
        MonsterState& At(size_t index) { return m_monsters[index]; }
        size_t Size() const { return m_monsters.size(); }
        std::span<MonsterState> All() { return m_monsters; }

    private:
        ZoneCells& m_cells;
        const ZoneArea& m_area;
        // 몬스터 ID는 vector 인덱스다. 죽은 몬스터도 리스폰을 위해 남겨 둔다.
        std::vector<MonsterState> m_monsters;
    };
}

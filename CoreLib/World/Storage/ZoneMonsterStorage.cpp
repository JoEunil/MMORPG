module;
#include <algorithm>
#include <span>
#include <cstdint>

module Core.World.Storage.ZoneMonsterStorage;
import Core.Packet.PacketConfig;
import Core.World.Cell;

namespace Core {
    ZoneMonsterStorage::ZoneMonsterStorage(ZoneCells& cells, const ZoneArea& area)
        : m_cells(cells), m_area(area) {
        m_monsters.reserve(MAX_MONSTER_COUNT);
    }

    void ZoneMonsterStorage::LinkToCell(uint16_t index) {
        const auto& monster = m_monsters[index];
        m_cells[monster.cellY][monster.cellX].monsterIndexes.push_back(index);
    }

    bool ZoneMonsterStorage::SetPosition(MonsterState& monster, float x, float y) {
        bool cellChanged = false;
        const auto [cellX, cellY] = GetCell(x, y, m_area);
        if (cellX != monster.cellX || cellY != monster.cellY) {
            auto& oldMembers = m_cells[monster.cellY][monster.cellX].monsterIndexes;
            auto& newMembers = m_cells[cellY][cellX].monsterIndexes;
            newMembers.push_back(monster.internalID);
            const auto member = std::find(oldMembers.begin(), oldMembers.end(), monster.internalID);
            if (member != oldMembers.end()) {
                *member = oldMembers.back();
                oldMembers.pop_back();
            }
            monster.cellX = static_cast<uint8_t>(cellX);
            monster.cellY = static_cast<uint8_t>(cellY);
            cellChanged = true;
        }
        if (monster.x != x) monster.dirtyBit |= MonsterDirty::X;
        if (monster.y != y) monster.dirtyBit |= MonsterDirty::Y;
        monster.x = x;
        monster.y = y;
        return cellChanged;
    }

}

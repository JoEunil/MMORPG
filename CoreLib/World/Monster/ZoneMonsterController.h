#pragma once

#include <cstdint>
#include "../Storage/ZoneCharacterStorage.h"

namespace Core {
    class ZoneMonsterStorage;
    class ZoneSkillProcessor;
    class MonsterDeltaTracker;
    struct MonsterState;

    class ZoneMonsterController {
        const ZoneArea& area;
        ZoneCells& cells;
        ZoneCharacterStorage& characters;
        ZoneMonsterStorage& monsters;
        ZoneSkillProcessor& skills;
        MonsterDeltaTracker& monsterDeltas;
        const uint16_t zoneID;

        void MoveMonsterHome(MonsterState& monster);
        void UseMonsterSkill(MonsterState& monster);
        void SetMonsterPosition(MonsterState& monster, float x, float y);

    public:
        ZoneMonsterController(const ZoneArea& zoneArea, ZoneCells& zoneCells, ZoneCharacterStorage& characterStorage,
            ZoneMonsterStorage& monsterStorage, ZoneSkillProcessor& skillProcessor, MonsterDeltaTracker& tracker, uint16_t id)
            : area(zoneArea), cells(zoneCells), characters(characterStorage), monsters(monsterStorage), skills(skillProcessor),
              monsterDeltas(tracker), zoneID(id) {}

        void InitializeMonster();
        void UpdateMonster();
        bool MoveMonster(MonsterState& monster, float x, float y);
        void MoveToward(MonsterState& monster, CharacterState& character);
        void MoveAround(MonsterState& monster);
    };
}

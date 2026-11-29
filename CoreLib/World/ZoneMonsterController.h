#pragma once

#include "ZoneState.h"

namespace Core {
    class ZoneState::ZoneMonsterController {
        ZoneState& zone;

        void MoveMonsterHome(MonsterState& monster);
        void UseMonsterSkill(MonsterState& monster);
        void SetMonsterPosition(MonsterState& monster, float x, float y);

    public:
        explicit ZoneMonsterController(ZoneState& state) : zone(state) {}

        void InitializeMonster();
        void UpdateMonster();
        bool MoveMonster(MonsterState& monster, float x, float y);
        void MoveToward(MonsterState& monster, CharacterState& character);
        void MoveAround(MonsterState& monster);
    };
}

#include "pch.h"
#include "ZoneMonsterController.h"

namespace Core {
    void ZoneState::InitializeMonster() { ZoneMonsterController(*this).InitializeMonster(); }
    void ZoneState::UpdateMonster() { ZoneMonsterController(*this).UpdateMonster(); }
    bool ZoneState::MoveMonster(MonsterState& monster, float x, float y) {
        return ZoneMonsterController(*this).MoveMonster(monster, x, y);
    }
    void ZoneState::MoveToward(MonsterState& monster, CharacterState& character) {
        ZoneMonsterController(*this).MoveToward(monster, character);
    }
    void ZoneState::MoveAround(MonsterState& monster) { ZoneMonsterController(*this).MoveAround(monster); }
}

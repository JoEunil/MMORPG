#include "pch.h"
#include "ZoneState.h"

namespace Core {
    void ZoneState::InitializeMonster() { m_monsterController.InitializeMonster(); }
    void ZoneState::UpdateMonster() { m_monsterController.UpdateMonster(); }
    bool ZoneState::MoveMonster(MonsterState& monster, float x, float y) {
        return m_monsterController.MoveMonster(monster, x, y);
    }
    void ZoneState::MoveToward(MonsterState& monster, CharacterState& character) {
        m_monsterController.MoveToward(monster, character);
    }
    void ZoneState::MoveAround(MonsterState& monster) { m_monsterController.MoveAround(monster); }
}

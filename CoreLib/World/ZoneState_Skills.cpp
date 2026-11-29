#include "pch.h"
#include "ZoneState.h"

namespace Core {
    void ZoneState::Skill(uint64_t sessionID, uint8_t skillSlot, float aimAngle) {
        m_skills.Skill(sessionID, skillSlot, aimAngle);
    }

    void ZoneState::SkillCoolDown() { m_skills.SkillCoolDown(); }
    void ZoneState::ApplySkill() { m_skills.ApplySkill(); }
    void ZoneState::PopSkill(int idx, std::vector<ActiveSkill>& list) { m_skills.PopSkill(idx, list); }
    void ZoneState::ProcessCellActiveSkills(Cell& cell) { m_skills.ProcessCellActiveSkills(cell); }
    void ZoneState::ApplyHit(std::optional<std::reference_wrapper<CharacterState>> caster, ActiveSkill& skill, int idx) {
        m_skills.ApplyHit(caster, skill, idx);
    }
}

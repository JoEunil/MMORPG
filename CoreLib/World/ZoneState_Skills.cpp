#include "pch.h"
#include "ZoneSkillProcessor.h"

namespace Core {
    void ZoneState::Skill(uint64_t sessionID, uint8_t skillSlot, float aimAngle) {
        ZoneSkillProcessor(*this).Skill(sessionID, skillSlot, aimAngle);
    }

    void ZoneState::SkillCoolDown() { ZoneSkillProcessor(*this).SkillCoolDown(); }
    void ZoneState::ApplySkill() { ZoneSkillProcessor(*this).ApplySkill(); }
    void ZoneState::PopSkill(int idx, std::vector<ActiveSkill>& list) { ZoneSkillProcessor(*this).PopSkill(idx, list); }
    void ZoneState::ProcessCellActiveSkills(Cell& cell) { ZoneSkillProcessor(*this).ProcessCellActiveSkills(cell); }
    void ZoneState::ApplyHit(std::optional<std::reference_wrapper<CharacterState>> caster, ActiveSkill& skill, int idx) {
        ZoneSkillProcessor(*this).ApplyHit(caster, skill, idx);
    }
}

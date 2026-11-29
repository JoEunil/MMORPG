#pragma once

#include "ZoneState.h"

namespace Core {
    class ZoneState::ZoneSkillProcessor {
        ZoneState& zone;

        bool TryResolveSkillCaster(ActiveSkill& skill, std::optional<std::reference_wrapper<CharacterState>>& caster);
        void ApplyPlayerHit(CharacterState& caster, const ActiveSkill& skill, const Data::SkillData& skillData, int idx);
        void ApplyMonsterHit(const ActiveSkill& skill, const Data::SkillData& skillData, int idx);
        void GrantMonsterReward(const CharacterState& character, uint64_t gold);

    public:
        explicit ZoneSkillProcessor(ZoneState& state) : zone(state) {}

        void Skill(uint64_t sessionID, uint8_t skillSlot, float aimAngle);
        void SkillCoolDown();
        void ApplySkill();
        void PopSkill(int idx, std::vector<ActiveSkill>& list);
        void ProcessCellActiveSkills(Cell& cell);
        void ApplyHit(std::optional<std::reference_wrapper<CharacterState>> caster, ActiveSkill& skill, int idx);
        void RegisterMonsterSkill(MonsterState& monster, uint16_t skillID);
    };
}

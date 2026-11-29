#include "pch.h"
#include "ZoneSkillProcessor.h"
#include "../Cache/CacheCommandSender.h"
#include "../Response/Interface/IServerResponseQueue.h"
#include "../Packet/PacketWriter.h"
#include <cmath>
#include <utility>

namespace Core {
    static const uint8_t NONE_SKILL = 255;

    void ZoneState::ZoneSkillProcessor::Skill(uint64_t sessionID, uint8_t skillSlot, float aimAngle) {
        if (skillSlot == NONE_SKILL || !std::isfinite(aimAngle) || aimAngle < 0 || aimAngle >= 360) {
            return;
        }
        auto* found = zone.FindCharacter(sessionID);
        if (!found) {
            return;
        }
        auto& character = *found;
        if (skillSlot >= character.skillSlotCnt || skillSlot >= character.skillSlot.size()) {
            gameLogger->LogInfo("zone state", "invalid skill slot", {{"sessionID", sessionID}, {"skillSlot", skillSlot}});
            zone.m_cheatList.emplace_back(sessionID, 1);
            return;
        }
        auto& skill = character.skillSlot[skillSlot];
        if (skill.skillID >= Data::skillList.size()) {
            zone.m_cheatList.emplace_back(sessionID, 1);
            return;
        }
        const Data::SkillData& skillInfo = Data::skillList[skill.skillID];

        if (skill.skillCoolDownTick != 0 || character.mp < skillInfo.mana) // 스킬 시전 불가능한 상태
            return;
        character.mp -= skillInfo.mana;
        if (skillInfo.mana != 0) {
            character.dirtyBit |= 0x02;
        }
        skill.skillCoolDownTick = skillInfo.coolDown;
        zone.m_cells[character.cellY][character.cellX].activeSkills.emplace_back(0, sessionID, character.zoneInternalID, 0, skillSlot, character.dir, character.x,
            character.y, skill.skillID, 0, 0, aimAngle);
    }


    void ZoneState::ZoneSkillProcessor::SkillCoolDown() {
        for (auto& character : zone.m_characters.All())
        {
            if (character.hp <= 0) character.parryWindowTicks = 0;
            else if (character.parryWindowTicks != 0) --character.parryWindowTicks;
            if (character.parryCooldownTicks != 0) --character.parryCooldownTicks;
            character.itemUse.AdvanceTick();
            for (int i = 0; i < character.skillSlotCnt; i++) {
                if (character.skillSlot[i].skillCoolDownTick != 0)
                    character.skillSlot[i].skillCoolDownTick--;
            }
        }
        for (int i = 0; i < CELLS_Y; i++)
        {
            for (int j = 0; j < CELLS_X; j++)
            {
                auto& cell = zone.m_cells[i][j];
                for (auto& skill : cell.activeSkills)
                {
                    skill.currentTick++;
                }
            }
        }
    }

    void ZoneState::ZoneSkillProcessor::ApplySkill() {

        for (int i = 0; i < CELLS_Y; i++)
        {
            for (int j = 0; j < CELLS_X; j++)
            {
                auto& cell = zone.m_cells[i][j];
                ProcessCellActiveSkills(cell);
            }
        }
    }

    void ZoneState::ZoneSkillProcessor::PopSkill(int idx, std::vector<ActiveSkill>& list) {
        std::swap(list[idx], list.back());
        list.pop_back();
    }

    bool ZoneState::ZoneSkillProcessor::TryResolveSkillCaster(ActiveSkill& skill, std::optional<std::reference_wrapper<CharacterState>>& caster) {
        if (skill.casterType == 0) {
            auto* character = zone.FindCharacter(skill.sessionId);
            if (character == nullptr)
                return false;
            caster = *character;
            skill.x = character->x;
            skill.y = character->y;
        }
        else {
            const auto& monster = zone.m_monsters.At(skill.monsterId);
            if (monster.hp == 0)
                return false;
            skill.x = monster.x;
            skill.y = monster.y;
        }
        return true;
    }

    void ZoneState::ZoneSkillProcessor::ProcessCellActiveSkills(Cell& cell) {
        for (int k = 0; k < cell.activeSkills.size(); k++)
        {
            auto& skill = cell.activeSkills[k];
            const auto& skillData = skill.casterType == 0 ? Data::skillList[skill.skillId] : Data::monsterSkillList[skill.skillId];
            if (skill.currentTick < skillData.phases[skill.currentPhase].tick) {
                continue;
            }
            std::optional<std::reference_wrapper<CharacterState>> caster;
            if (!TryResolveSkillCaster(skill, caster)) {
                PopSkill(k, cell.activeSkills);
                k--;
                continue;
            }
            // Keep the timer list stable; resolve each phase around the caster's current position.
            const auto [cellX, cellY] = GetCell(skill.x, skill.y, zone.m_area);
            const int effectCellIndex = cellY * CELLS_X + cellX;
            auto actionID = skillData.phases[skill.currentPhase].actionID;
            if (actionID == Data::SkillActionType::Hit)
                ApplyHit(caster, skill, effectCellIndex);
            zone.m_cells[cellY][cellX].actionResults.emplace_back(
            skill.casterType,
            skill.zoneInternalId,
            skill.monsterId,
            skill.skillSlot,
            skill.dir,
            skill.x,
            skill.y,
            skill.skillId,
            skill.currentPhase,
            skill.casterType == 0 ? skill.aimAngle : (skill.dir == 0 ? 0.0f : skill.dir == 1 ? 180.0f : skill.dir == 2 ? 270.0f : 90.0f)
                );
            if (++skill.currentPhase >= skillData.phases.size()) {
                PopSkill(k, cell.activeSkills);
                k--;
                continue;

            }
            skill.currentTick = 0;
        }
    }

    void ZoneState::ZoneSkillProcessor::ApplyHit(std::optional<std::reference_wrapper<CharacterState>> c, ActiveSkill& skill, int idx) {
        zone.perfCollector->AddHitCnt(zone.m_zoneID);
        const auto& skillData = skill.casterType == 0 ? Data::skillList[skill.skillId] : Data::monsterSkillList[skill.skillId];
        if (skill.casterType == 0)
            ApplyPlayerHit(c.value().get(), skill, skillData, idx);
        else
            ApplyMonsterHit(skill, skillData, idx);
    }

    void ZoneState::ZoneSkillProcessor::ApplyPlayerHit(CharacterState& caster, const ActiveSkill& skill, const Data::SkillData& skillData, int idx) {
        auto& phase = skillData.phases[skill.currentPhase];
        bool AOE = skillData.flags & Data::SkillFlags::AreaOfEffect;
        for (auto& cellIdx : AOI[idx]) {
            auto& cell = zone.m_cells[cellIdx / CELLS_X][cellIdx % CELLS_X];
            for (uint16_t mon : cell.monsterIndexes)
            {
                if (zone.m_monsters.At(mon).hp == 0)
                    continue;
                if (phase.range.InRangeAngle(skill.aimAngle, skill.x, skill.y, zone.m_monsters.At(mon).x, zone.m_monsters.At(mon).y))
                {
                    auto damage = caster.EffectiveAttack() * phase.attack;
                    if (skillData.flags & Data::SkillFlags::Critical) {
                        // critical 적용..
                        damage *= 2;
                    }
                    zone.m_monsters.At(mon).hp -= damage;
                    if (zone.m_monsters.At(mon).hp <= 0) {
                        zone.m_monsters.At(mon).hp = 0;
                        // 일단 막타 친 사람만 보상..
                        // 보스몬스터의 경우 hitter list로 보상 분배하도록 처리해야됨.
                        caster.AddExperience(zone.m_monsters.At(mon).data->reward.exp);
                        if (zone.m_monsters.At(mon).data->id <= 1) GrantMonsterReward(caster, zone.m_monsters.At(mon).data->reward.gold);
                        zone.m_cells[caster.cellY][caster.cellX].dirtyChar.push_back(caster.zoneInternalID);
                    }
                    zone.m_monsters.At(mon).SetAggro(caster.zoneInternalID);
                    zone.m_monsters.At(mon).dirtyBit |= 0x01; // hp
                    if (!AOE)
                        break;
                }
            }
        }
    }

    void ZoneState::ZoneSkillProcessor::ApplyMonsterHit(const ActiveSkill& skill, const Data::SkillData& skillData, int idx) {
        auto& phase = skillData.phases[skill.currentPhase];
        bool AOE = skillData.flags & Data::SkillFlags::AreaOfEffect;
        auto& caster = zone.m_monsters.At(skill.monsterId);
        for (auto& cellIdx : AOI[idx]) {
            auto& cell = zone.m_cells[cellIdx / CELLS_X][cellIdx % CELLS_X];
            for (auto session : cell.charSessions) {
                auto* target = zone.m_characters.Find(session);
                if (!target)
                    continue;
                auto& character = *target;

                if (character.hp > 0 && phase.range.InRange(skill.dir, skill.x, skill.y, character.x, character.y))
                {
                    uint64_t damage = static_cast<uint64_t>(caster.data->attack) * phase.attack;
                    if (skillData.flags & Data::SkillFlags::Critical) {
                        // critical 적용..
                        damage = damage > UINT64_MAX / 2 ? UINT64_MAX : damage * 2;
                    }
                    // Skill 0 is the untelegraphed basic attack; it neither blocks nor consumes parry.
                    if (skill.skillId != 0 && damage > 0 && character.parryWindowTicks != 0) {
                        character.parryWindowTicks = 0;
                        zone.m_cells[character.cellY][character.cellX].actionResults.push_back({0, character.zoneInternalID, 0,
                            Data::parrySkillSlot, character.dir, character.x, character.y, Data::parrySkillID, 1,
                            character.dir == 0 ? 0.0f : character.dir == 1 ? 180.0f : character.dir == 2 ? 270.0f : 90.0f});
                        if (!AOE) return; // This attack was consumed, including across adjacent AOI cells.
                        continue;
                    }
                    damage = character.DamageAfterDefense(damage);
                    character.hp = damage >= static_cast<uint64_t>(character.hp) ? 0 : character.hp - static_cast<int>(damage);
                    if (character.hp <= 0) {
                        character.hp = 0;
                        character.parryWindowTicks = 0;
                    }
                    else
                        caster.aggroTick = 0; // 공격시에도 어그로 틱 초기화.
                    character.dirtyBit |= 0x01; // hp
                    cell.dirtyChar.push_back(character.zoneInternalID);
                    if (!AOE)
                        break;
                }
            }
        }
    }

    void ZoneState::ZoneSkillProcessor::GrantMonsterReward(const CharacterState& character, uint64_t gold) {
        const auto sessionID = character.sessionID;
        if (zone.cacheCommands->EnqueueGoldDeposit(sessionID, character.characterID, gold) == Base::EnqueueResult::Rejected) {
            errorLogger->LogError("monster reward", "gold deposit queue rejected", {{"characterID", character.characterID}});
            zone.responses->Enqueue(sessionID, zone.writer->WriteGoldReward(0));
        }
    }
    void ZoneState::ZoneSkillProcessor::RegisterMonsterSkill(MonsterState& monster, uint16_t skillID) {
        zone.m_cells[monster.cellY][monster.cellX].activeSkills.emplace_back(
            1, 0, 0, monster.internalID, 0, monster.dir, monster.x, monster.y, skillID, 0, 0);
    }
}

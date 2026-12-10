module;
#include <cmath>
#include <cstdint>

module Core.World.Character.ZoneSkillProcessor;
import <limits>;
import <utility>;
import <functional>;
import <optional>;
import <vector>;

import Core.World.Storage.ZoneMonsterStorage;
import Core.World.WorldConfig;
import Core.CorePerfCollector;
import Core.Data.SkillData;
import Core.Cache.CacheCommandSender;
import Core.Response.ServerResponseWorker.IServerResponseQueue;
import Core.Packet.PacketWriter;
import Base.Queue.BackPressurePolicy;
import Core.Data.MonsterData;
import Core.World.Cell;
import Core.World.Character.CharacterState;

namespace Core {
    static const uint8_t NONE_SKILL = 255;

    void ZoneSkillProcessor::Skill(uint64_t sessionID, uint8_t skillSlot, float aimAngle) {
        if (skillSlot == NONE_SKILL || !std::isfinite(aimAngle) || aimAngle < 0 || aimAngle >= 360) {
            return;
        }
        auto* found = characters.Find(sessionID);
        if (!found) {
            return;
        }
        auto& character = *found;
        if (skillSlot >= character.skillSlotCnt || skillSlot >= character.skillSlot.size()) {
            gameLogger->LogInfo("ZoneSkillProcessor", "invalid skill slot", {{"func", __func__}, {"sessionID", sessionID}, {"skillSlot", skillSlot}});
            cheatList.emplace_back(sessionID, 1);
            return;
        }
        auto& skill = character.skillSlot[skillSlot];
        if (skill.skillID >= Data::skillList.size()) {
            cheatList.emplace_back(sessionID, 1);
            return;
        }
        const Data::SkillData& skillInfo = Data::skillList[skill.skillID];

        if (skill.skillCoolDownTick != 0 || std::cmp_less(character.mp, skillInfo.mana)) // 스킬 시전 불가능한 상태
            return;
        character.mp -= skillInfo.mana;
        if (skillInfo.mana != 0) {
            character.dirtyBit |= CharacterDirty::Mp;
        }
        skill.skillCoolDownTick = skillInfo.coolDown;
        cells[character.cellY][character.cellX].activeSkills.emplace_back(0, sessionID, character.zoneInternalID, 0, skillSlot, character.dir, character.x,
            character.y, skill.skillID, 0, 0, aimAngle);
    }


    void ZoneSkillProcessor::AdvanceTimers() {
        AdvanceCharacterTimers();
        AdvanceActiveSkillTimers();
    }

    void ZoneSkillProcessor::AdvanceCharacterTimers() {
        for (auto& character : characters.All())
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
    }

    void ZoneSkillProcessor::AdvanceActiveSkillTimers() {
        for (int i = 0; i < CELLS_Y; i++)
        {
            for (int j = 0; j < CELLS_X; j++)
            {
                auto& cell = cells[i][j];
                for (auto& skill : cell.activeSkills)
                {
                    skill.currentTick++;
                }
            }
        }
    }

    void ZoneSkillProcessor::ApplySkill() {

        for (int i = 0; i < CELLS_Y; i++)
        {
            for (int j = 0; j < CELLS_X; j++)
            {
                auto& cell = cells[i][j];
                ProcessCellActiveSkills(cell);
            }
        }
    }

    void ZoneSkillProcessor::PopSkill(int idx, std::vector<ActiveSkill>& list) {
        std::swap(list[idx], list.back());
        list.pop_back();
    }

    bool ZoneSkillProcessor::TryResolveSkillCaster(ActiveSkill& skill, std::optional<std::reference_wrapper<CharacterState>>& caster) {
        if (skill.casterType == 0) {
            auto* character = characters.Find(skill.sessionId);
            if (character == nullptr)
                return false;
            caster = *character;
            skill.x = character->x;
            skill.y = character->y;
        }
        else {
            const auto& monster = monsters.At(skill.monsterId);
            if (monster.hp == 0)
                return false;
            skill.x = monster.x;
            skill.y = monster.y;
        }
        return true;
    }

    void ZoneSkillProcessor::ProcessCellActiveSkills(Cell& cell) {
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
            const auto [cellX, cellY] = GetCell(skill.x, skill.y, area);
            const int effectCellIndex = cellY * CELLS_X + cellX;
            auto actionID = skillData.phases[skill.currentPhase].actionID;
            if (actionID == Data::SkillActionType::Hit)
                ApplyHit(caster, skill, effectCellIndex);
            RecordSkillAction(skill, cells[cellY][cellX]);
            if (!AdvanceToNextPhase(skill, skillData)) {
                PopSkill(k, cell.activeSkills);
                k--;
                continue;
            }
        }
    }

    void ZoneSkillProcessor::RecordSkillAction(const ActiveSkill& skill, Cell& cell) {
        cell.actionResults.emplace_back(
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
    }

    bool ZoneSkillProcessor::AdvanceToNextPhase(ActiveSkill& skill, const Data::SkillData& skillData) {
        if (++skill.currentPhase >= skillData.phases.size())
            return false;
        skill.currentTick = 0;
        return true;
    }

    void ZoneSkillProcessor::ApplyHit(std::optional<std::reference_wrapper<CharacterState>> c, ActiveSkill& skill, int idx) {
        perfCollector->AddHitCnt(zoneID);
        const auto& skillData = skill.casterType == 0 ? Data::skillList[skill.skillId] : Data::monsterSkillList[skill.skillId];
        if (skill.casterType == 0)
            ApplyPlayerHit(c.value().get(), skill, skillData, idx);
        else
            ApplyMonsterHit(skill, skillData, idx);
    }

    namespace {
        float DistanceSq(const ActiveSkill& skill, float x, float y) {
            const float dx = x - skill.x;
            const float dy = y - skill.y;
            return dx * dx + dy * dy;
        }
    }

    void ZoneSkillProcessor::ApplyPlayerHit(CharacterState& caster, const ActiveSkill& skill, const Data::SkillData& skillData, int idx) {
        if (skillData.flags & Data::SkillFlags::AreaOfEffect) {
            ApplyAreaHitToMonsters(caster, skill, skillData, idx);
            return;
        }
        if (auto* target = FindNearestMonsterInRange(skill, skillData.phases[skill.currentPhase], idx))
            ApplyHitToMonster(caster, *target, skill, skillData);
    }

    void ZoneSkillProcessor::ApplyAreaHitToMonsters(CharacterState& caster, const ActiveSkill& skill, const Data::SkillData& skillData, int idx) {
        const auto& phase = skillData.phases[skill.currentPhase];
        for (auto cellIdx : AOI[idx]) {
            for (uint16_t mon : cells[cellIdx / CELLS_X][cellIdx % CELLS_X].monsterIndexes) {
                auto& monster = monsters.At(mon);
                if (monster.hp != 0 && phase.range.InRangeAngle(skill.aimAngle, skill.x, skill.y, monster.x, monster.y))
                    ApplyHitToMonster(caster, monster, skill, skillData);
            }
        }
    }

    // Searches every AOI cell so a range crossing a Cell boundary still yields one target.
    // Ties keep the first monster found.
    MonsterState* ZoneSkillProcessor::FindNearestMonsterInRange(const ActiveSkill& skill, const Data::SkillPhase& phase, int idx) {
        MonsterState* nearest = nullptr;
        float nearestDistance = 0.0f;
        for (auto cellIdx : AOI[idx]) {
            for (uint16_t mon : cells[cellIdx / CELLS_X][cellIdx % CELLS_X].monsterIndexes) {
                auto& monster = monsters.At(mon);
                if (monster.hp == 0 || !phase.range.InRangeAngle(skill.aimAngle, skill.x, skill.y, monster.x, monster.y))
                    continue;
                const float distance = DistanceSq(skill, monster.x, monster.y);
                if (!nearest || distance < nearestDistance) {
                    nearest = &monster;
                    nearestDistance = distance;
                }
            }
        }
        return nearest;
    }

    void ZoneSkillProcessor::ApplyHitToMonster(CharacterState& caster, MonsterState& target,
        const ActiveSkill& skill, const Data::SkillData& skillData) {
        const auto& phase = skillData.phases[skill.currentPhase];
        auto damage = caster.EffectiveAttack() * phase.attack;
        if (skillData.flags & Data::SkillFlags::Critical) {
            // critical 적용..
            damage *= 2;
        }
        target.hp -= damage;
        if (target.hp <= 0) {
            target.hp = 0;
            // 일단 막타 친 사람만 보상..
            // 보스몬스터의 경우 hitter list로 보상 분배하도록 처리해야됨.
            caster.AddExperience(target.data->reward.exp);
            if (target.data->id <= 1) GrantMonsterReward(caster, target.data->reward.gold);
            characters.AddToDirtyList(caster);
        }
        target.SetAggro(caster.zoneInternalID);
        target.dirtyBit |= MonsterDirty::Hp;
    }

    void ZoneSkillProcessor::ApplyMonsterHit(const ActiveSkill& skill, const Data::SkillData& skillData, int idx) {
        auto& caster = monsters.At(skill.monsterId);
        if (skillData.flags & Data::SkillFlags::AreaOfEffect) {
            ApplyAreaHitToCharacters(caster, skill, skillData, idx);
            return;
        }
        // A parry by the chosen target consumes the whole single-target attack.
        if (auto* target = FindNearestCharacterInRange(skill, skillData.phases[skill.currentPhase], idx))
            ApplyHitToCharacter(caster, *target, skill, skillData);
    }

    // Each target parries only its own hit; the area attack continues for the others.
    void ZoneSkillProcessor::ApplyAreaHitToCharacters(MonsterState& caster, const ActiveSkill& skill, const Data::SkillData& skillData, int idx) {
        const auto& phase = skillData.phases[skill.currentPhase];
        for (auto cellIdx : AOI[idx]) {
            for (auto session : cells[cellIdx / CELLS_X][cellIdx % CELLS_X].charSessions) {
                auto* character = characters.Find(session);
                if (character && character->hp > 0 && phase.range.InRange(skill.dir, skill.x, skill.y, character->x, character->y))
                    ApplyHitToCharacter(caster, *character, skill, skillData);
            }
        }
    }

    // Same nearest-target rule as FindNearestMonsterInRange.
    CharacterState* ZoneSkillProcessor::FindNearestCharacterInRange(const ActiveSkill& skill, const Data::SkillPhase& phase, int idx) {
        CharacterState* nearest = nullptr;
        float nearestDistance = 0.0f;
        for (auto cellIdx : AOI[idx]) {
            for (auto session : cells[cellIdx / CELLS_X][cellIdx % CELLS_X].charSessions) {
                auto* character = characters.Find(session);
                if (!character || character->hp <= 0 || !phase.range.InRange(skill.dir, skill.x, skill.y, character->x, character->y))
                    continue;
                const float distance = DistanceSq(skill, character->x, character->y);
                if (!nearest || distance < nearestDistance) {
                    nearest = character;
                    nearestDistance = distance;
                }
            }
        }
        return nearest;
    }

    ZoneSkillProcessor::CharacterHitResult ZoneSkillProcessor::ApplyHitToCharacter(MonsterState& caster,
        CharacterState& character, const ActiveSkill& skill, const Data::SkillData& skillData) {
        const auto& phase = skillData.phases[skill.currentPhase];
        uint64_t damage = static_cast<uint64_t>(caster.data->attack) * phase.attack;
        if (skillData.flags & Data::SkillFlags::Critical) {
            // critical 적용..
            damage = damage > std::numeric_limits<uint64_t>::max() / 2 ? std::numeric_limits<uint64_t>::max() : damage * 2;
        }
        // Skill 0 is the untelegraphed basic attack; it neither blocks nor consumes parry.
        if (skill.skillId != 0 && damage > 0 && character.parryWindowTicks != 0) {
            character.parryWindowTicks = 0;
            cells[character.cellY][character.cellX].actionResults.push_back(ActionResult{
                .casterType = 0,
                .zoneInternalId = character.zoneInternalID,
                .monsterId = 0,
                .skillSlot = Data::parrySkillSlot,
                .dir = character.dir,
                .x = character.x,
                .y = character.y,
                .skilIId = Data::parrySkillID,
                .skillPhase = 1,
                .aimAngle = character.dir == 0 ? 0.0f : character.dir == 1 ? 180.0f : character.dir == 2 ? 270.0f : 90.0f
            });
            return CharacterHitResult::Parried;
        }
        damage = character.DamageAfterDefense(damage);
        character.hp = damage >= static_cast<uint64_t>(character.hp) ? 0 : character.hp - static_cast<int>(damage);
        if (character.hp <= 0) {
            character.hp = 0;
            character.parryWindowTicks = 0;
        }
        else
            caster.aggroTick = 0; // 공격시에도 어그로 틱 초기화.
        character.dirtyBit |= CharacterDirty::Hp;
        characters.AddToDirtyList(character);
        return CharacterHitResult::Damaged;
    }

    void ZoneSkillProcessor::GrantMonsterReward(const CharacterState& character, uint64_t gold) {
        const auto sessionID = character.sessionID;
        if (cacheCommands->EnqueueGoldDeposit(sessionID, character.characterID, gold) == Base::EnqueueResult::Rejected) {
            errorLogger->LogError("ZoneSkillProcessor", "gold deposit queue rejected", {{"func", __func__}, {"sessionID", sessionID}, {"characterID", character.characterID}, {"gold", gold}});
            responses->Enqueue(sessionID, writer->WriteGoldReward(0));
        }
    }
    void ZoneSkillProcessor::RegisterMonsterSkill(MonsterState& monster, uint16_t skillID) {
        cells[monster.cellY][monster.cellX].activeSkills.emplace_back(
            1, 0, 0, monster.internalID, 0, monster.dir, monster.x, monster.y, skillID, 0, 0);
    }
}

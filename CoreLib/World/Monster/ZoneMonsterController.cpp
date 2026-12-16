module;
#include "../../Data/Generated/MonsterSpawns.inc"
#include <cmath>
#include <cstdint>

module Core.World.Monster.Controller;
import <algorithm>;
import <stdexcept>;
import <optional>;
import <utility>;

import Core.World.Storage.Monster;
import Core.World.Character.Skill;
import Core.World.Snapshot.MonsterDelta;
import Core.World.Config;
import Core.World.Map;
import Core.Data.HuntingZone;
import Core.Data.Monster;
import Core.Data.Skill;
import Core.Packet.Config;
import Core.World.Cell;
import Core.World.Character.State;

namespace Core {
    namespace {
        constexpr float MONSTER_WANDER_RADIUS = 6.0f;
        constexpr float MONSTER_WANDER_SPEED = 0.375f * WORLD_MOVEMENT_SCALE;
        constexpr float MONSTER_CHASE_SPEED_SCALE = 0.75f;
        constexpr float MONSTER_ARRIVAL_DISTANCE = 0.05f;

        std::optional<std::pair<float, float>> TrySpawnAt(int x, int y) {
            const float spawnX = static_cast<float>(x);
            const float spawnY = static_cast<float>(y);
            if (!WorldMap::CanStandAt(spawnX, spawnY))
                return std::nullopt;
            return std::pair{spawnX, spawnY};
        }

        std::pair<float, float> ChooseSpawn(const CellArea& area) {
            const int minX = static_cast<int>(area.x_min) + Data::MONSTER_SPAWN_EDGE_INSET;
            const int minY = static_cast<int>(area.y_min) + Data::MONSTER_SPAWN_EDGE_INSET;
            const int width = static_cast<int>(area.x_max - area.x_min - Data::MONSTER_SPAWN_EDGE_INSET);
            const int height = static_cast<int>(area.y_max - area.y_min - Data::MONSTER_SPAWN_EDGE_INSET);
            if (width <= 0 || height <= 0)
                throw std::runtime_error("Monster spawn cell is smaller than the spawn edge inset.");

            const int x = minX + rand() % width; // 제약: x를 먼저 뽑는다. 인자 안에서 뽑으면 평가 순서가 정해지지 않는다.
            const int y = minY + rand() % height;
            if (const auto spawn = TrySpawnAt(x, y))
                return *spawn;
            for (int row = minY; row < minY + height; ++row)
                for (int column = minX; column < minX + width; ++column)
                    if (const auto spawn = TrySpawnAt(column, row))
                        return *spawn;
            throw std::runtime_error("World map has no legal monster spawn in an authored cell.");
        }

        uint32_t NextWanderValue(MonsterState& monster) {
            uint32_t value = monster.wanderSeed;
            value ^= value << 13;
            value ^= value >> 17;
            value ^= value << 5;
            monster.wanderSeed = value == 0 ? 0xA341316Cu : value;
            return monster.wanderSeed;
        }

        void SetDirection(MonsterState& monster, uint8_t direction) {
            if (monster.dir == direction) return;
            monster.dir = direction;
            monster.dirtyBit |= MonsterDirty::Dir;
        }

        MonsterBehavior HomeBehavior(const MonsterState& monster) {
            if (std::abs(monster.spawnX - monster.x) > MONSTER_WANDER_RADIUS ||
                std::abs(monster.spawnY - monster.y) > MONSTER_WANDER_RADIUS)
                return MonsterBehavior::Returning;
            return MonsterBehavior::Wandering;
        }

        void PauseWandering(MonsterState& monster) {
            monster.wanderTargetX = monster.x;
            monster.wanderTargetY = monster.y;
            monster.wanderPauseTicks = static_cast<uint8_t>(10u + NextWanderValue(monster) % 21u);
        }

        const Data::SkillData& NextMonsterSkill(const MonsterState& monster, const Data::SkillTable& skills) {
            const auto& phase = monster.data->phases[monster.phase];
            return skills.monster[phase.steps[monster.skillStep & (phase.stepCnt - 1)].skillID];
        }

        float MonsterApproachRangeSquared(const MonsterState& monster, const Data::SkillData& skill) {
            if (monster.data->id <= 1 && skill.skillID == 0) {
                const auto hit = std::find_if(skill.phases.begin(), skill.phases.end(), [](const Data::SkillPhase& phase) {
                    return phase.actionID == Data::SkillActionType::Hit;
                });
                if (hit != skill.phases.end() && hit->range.type == Data::SkillRangeType::Circle)
                    return hit->range.radius * hit->range.radius;
            }
            // The non-basic cast trigger is still sqrt(2) metres, independently of the hit area.
            return 2.0f;
        }

        void EnterDeadState(MonsterState& monster) {
            // Do not restart the respawn timer when processing another dead tick.
            monster.behavior = MonsterBehavior::Dead;
        }

        void EndCombat(MonsterState& monster) {
            monster.aggro = 0;
            monster.aggroTick = 0;
            monster.behavior = HomeBehavior(monster);
            PauseWandering(monster);
        }

        void AdvanceCombatPhase(MonsterState& monster) {
            monster.phase++;
            monster.tick = 0;
            monster.skillStep = 0;
        }

        void UpdateCombatBehavior(MonsterState& monster, const CharacterState& target, const Data::SkillTable& skills) {
            const auto& phase = monster.data->phases[monster.phase];
            const auto& step = phase.steps[monster.skillStep & (phase.stepCnt - 1)];
            const auto& skill = skills.monster[step.skillID];
            const float dx = target.x - monster.x, dy = target.y - monster.y;
            if (monster.tick >= step.delayTicks &&
                (monster.data->id == 2 || dx * dx + dy * dy <= MonsterApproachRangeSquared(monster, skill)))
                monster.behavior = MonsterBehavior::Attacking;
            else
                monster.behavior = MonsterBehavior::Chasing;
        }

        void FinishReturnStep(MonsterState& monster) {
            monster.behavior = HomeBehavior(monster);
            if (monster.behavior == MonsterBehavior::Wandering)
                PauseWandering(monster);
        }
    }

    void ZoneMonsterController::RespawnMonster(MonsterState& monster) {
        SetMonsterPosition(monster, monster.spawnX, monster.spawnY);
        monster.Respawn();
        monsterDeltas.MarkRespawn(monster.internalID);
    }

    void ZoneMonsterController::InitializeMonster() {
        static_assert(CELLS_X == 5 && CELLS_Y == 5, "Revalidate authored monster spawn cell counts.");
        static_assert(ZONE_COUNT == 6, "Revalidate authored Zone density count.");
        static_assert([] {
            for (int zone = 0; zone < ZONE_COUNT; ++zone) {
                const int bossCount = Data::MONSTER_BOSS_COUNTS[zone];
                if (bossCount < 0 || bossCount > 1) return false;
                int64_t total = bossCount;
                for (int cell = 0; cell < 25; ++cell) {
                    const int regular = Data::MONSTER_REGULAR_COUNTS[zone][cell];
                    const int strong = Data::MONSTER_STRONG_COUNTS[zone][cell];
                    if (regular < 0 || strong < 0 || (cell == 12 && (regular != 0 || strong != 0)))
                        return false;
                    total += regular + strong;
                }
                if (total > MAX_MONSTER_COUNT || (zone + 1 == TOWN_ZONE_ID && total != 0)) return false;
            }
            return true;
        }(), "Authored Zone spawn counts exceed capacity or occupy protected cells.");
        if (zoneID < 1 || zoneID > ZONE_COUNT)
            throw std::runtime_error("Monster spawning requires a valid field Zone.");
        static_assert(Data::MONSTER_TOWN_ZONE_ID == TOWN_ZONE_ID, "Town spawn authoring must match server ownership.");
        if (zoneID == TOWN_ZONE_ID) return;
        const int zoneIndex = zoneID - 1;
        int uniqueId = 0;

        // Consume the Unity-authored per-Zone counts without changing monster behavior.
        for (int i = 0; i < CELLS_Y; i++)
        {
            for (int j = 0; j < CELLS_X; j++)
            {
                auto& cell = cells[i][j];
                auto& area = cell.area;
                const int cellIndex = i * CELLS_X + j;

                if (i == 2 && j == 2)
                    continue;

                // 일반 몬스터
                const int regularCount = Data::MONSTER_REGULAR_COUNTS[zoneIndex][cellIndex];
                for (int k = 0; k < regularCount; k++)
                {
                    const auto [spawnX, spawnY] = ChooseSpawn(area);

                    uint16_t monsterType = 0;

                    monsters.Emplace().Initialize(hunting.GetHuntingMonsterData(zoneID, monsterType), uniqueId, spawnX, spawnY, j, i);

                    monsters.LinkToCell(uniqueId);
                    uniqueId++;
                }

                // 조금 센 일반 몬스터
                const int strongCount = Data::MONSTER_STRONG_COUNTS[zoneIndex][cellIndex];
                for (int k = 0; k < strongCount; k++)
                {
                    const auto [spawnX, spawnY] = ChooseSpawn(area);

                    uint16_t monsterType = 1;

                    monsters.Emplace().Initialize(hunting.GetHuntingMonsterData(zoneID, monsterType), uniqueId, spawnX, spawnY, j, i);

                    monsters.LinkToCell(uniqueId);
                    uniqueId++;
                }
            }
        }

        // The authored hunting areas opt in to the existing boss pattern.
        if (Data::MONSTER_BOSS_COUNTS[zoneIndex] != 0)
        {
            int i = 2;
            int j = 2;
            auto& cell = cells[i][j];
            auto& area = cell.area;

            const float spawnX = (area.x_min + area.x_max) / 2.0f;
            const float spawnY = (area.y_min + area.y_max) / 2.0f;

            if (!WorldMap::CanTraverse(spawnX, spawnY, spawnX, spawnY))
                throw std::runtime_error("World map blocks the authored boss spawn.");

            uint16_t monsterType = 2;

            monsters.Emplace().Initialize(hunting.GetHuntingMonsterData(zoneID, monsterType), uniqueId, spawnX, spawnY, 2, 2);

            monsters.LinkToCell(uniqueId);
            uniqueId++;
        }
    }
    bool ZoneMonsterController::EvaluateTransitions(MonsterState& monster, CharacterState*& target) {
        target = nullptr;
        if (monster.hp == 0) {
            EnterDeadState(monster);
            return true;
        }

        const float aggroDx = monster.x - monster.aggroX;
        const float aggroDy = monster.y - monster.aggroY;
        if (monster.aggro != 0 &&
            (++monster.aggroTick >= monster.data->aggroTimeOut ||
             aggroDx * aggroDx + aggroDy * aggroDy >= monster.data->chaseDistance * monster.data->chaseDistance)) {
            EndCombat(monster);
        }

        // HP phases are attack patterns, separate from the behavior state.
        const auto& phase = monster.data->phases[monster.phase];
        if (monster.phase < monster.data->phasesCnt - 1 && monster.hp < phase.hpThresholdAbs) {
            AdvanceCombatPhase(monster);
            return false;
        }

        if (monster.aggro != 0) {
            target = characters.FindByInternalID(monster.aggro);
            if (!target || target->hp <= 0) {
                EndCombat(monster);
                return false;
            }
        }
        if (target)
            UpdateCombatBehavior(monster, *target, skillTable);
        else if (monster.behavior == MonsterBehavior::Chasing || monster.behavior == MonsterBehavior::Attacking)
            EndCombat(monster);
        return true;
    }

    ZoneMonsterController::MonsterOutcome ZoneMonsterController::RunBehavior(MonsterState& monster, CharacterState* target) {
        switch (monster.behavior) {
        case MonsterBehavior::Wandering:
            MoveAround(monster);
            return MonsterOutcome::None;
        case MonsterBehavior::Returning:
            MoveMonsterHome(monster);
            return MonsterOutcome::ReturnStepDone;
        case MonsterBehavior::Chasing:
            return MoveToward(monster, *target);
        case MonsterBehavior::Attacking: {
            const CharacterState& character = *target;
            const float dx = character.x - monster.x, dy = character.y - monster.y;
            if (monster.data->id != 2 && (dx != 0.0f || dy != 0.0f))
                SetDirection(monster, std::abs(dx) > std::abs(dy) ? (dx > 0 ? 3 : 2) : (dy > 0 ? 0 : 1));
            UseMonsterSkill(monster);
            return MonsterOutcome::None;
        }
        case MonsterBehavior::Dead:
            return --monster.respawnTick == 0 ? MonsterOutcome::RespawnDue : MonsterOutcome::None;
        }
        return MonsterOutcome::None;
    }

    void ZoneMonsterController::ApplyOutcome(MonsterState& monster, MonsterOutcome outcome) {
        switch (outcome) {
        case MonsterOutcome::ReturnStepDone:
            FinishReturnStep(monster);
            break;
        case MonsterOutcome::ChaseAborted:
            EndCombat(monster);
            break;
        case MonsterOutcome::RespawnDue:
            RespawnMonster(monster);
            break;
        case MonsterOutcome::None:
            break;
        }
    }

    void ZoneMonsterController::UpdateMonster() {
        for (auto& monster : monsters.All()) {
            monster.tick++;
            CharacterState* target = nullptr;
            if (!EvaluateTransitions(monster, target))
                continue;
            const auto outcome = RunBehavior(monster, target);
            ApplyOutcome(monster, outcome);
        }
    }

    void ZoneMonsterController::UseMonsterSkill(MonsterState& monster) {
        const auto& phase = monster.data->phases[monster.phase];
        const auto& step = phase.steps[monster.skillStep & (phase.stepCnt - 1)];
        skills.RegisterMonsterSkill(monster, step.skillID);
        monster.skillStep++;
        monster.tick = 0;
    }

    void ZoneMonsterController::SetMonsterPosition(MonsterState& monster, float x, float y) {
        monsters.SetPosition(monster, x, y);
    }

    bool ZoneMonsterController::MoveMonster(MonsterState& monster, float x, float y) {
        if (x < area.x_min || x > area.x_max || y < area.y_min || y > area.y_max ||
            !WorldMap::CanTraverse(monster.x, monster.y, x, y))
            return false;
        const float dx = x - monster.x;
        const float dy = y - monster.y;
        if (dx == 0.0f && dy == 0.0f) return true;
        SetDirection(monster, std::abs(dx) > std::abs(dy) ? (dx > 0 ? 3 : 2) : (dy > 0 ? 0 : 1));
        SetMonsterPosition(monster, x, y);
        return true;
    }

    ZoneMonsterController::MonsterOutcome ZoneMonsterController::MoveToward(MonsterState& monster, CharacterState& character) {
        const float dx = character.x - monster.x;
        const float dy = character.y - monster.y;
        const float rangeSquared = MonsterApproachRangeSquared(monster, NextMonsterSkill(monster, skillTable));
        if (dx * dx + dy * dy <= rangeSquared) return MonsterOutcome::None;

        const float speed = monster.data->moveSpeed * MONSTER_CHASE_SPEED_SCALE * WORLD_MOVEMENT_SCALE;
        const bool moveX = std::abs(dx) > std::abs(dy);
        const float along = moveX ? dx : dy;
        const float across = moveX ? dy : dx;
        const float remaining = std::sqrt(std::max(0.0f, rangeSquared - across * across));
        // Leave a small margin so rounding at the boundary cannot prevent the next cast.
        const float step = std::min(speed, std::abs(along) - std::max(0.0f, remaining - .001f));
        const float offset = std::copysign(step, along);
        const float x = monster.x + (moveX ? offset : 0.0f);
        const float y = monster.y + (moveX ? 0.0f : offset);

        const float aggroDx = x - monster.aggroX;
        const float aggroDy = y - monster.aggroY;
        if (aggroDx * aggroDx + aggroDy * aggroDy > monster.data->chaseDistance * monster.data->chaseDistance ||
            x < area.x_min || x > area.x_max || y < area.y_min || y > area.y_max) {
            return MonsterOutcome::ChaseAborted;
        }
        MoveMonster(monster, x, y);
        return MonsterOutcome::None;
    }

    void ZoneMonsterController::MoveMonsterHome(MonsterState& monster) {
        const float dx = monster.spawnX - monster.x;
        const float dy = monster.spawnY - monster.y;
        const bool moveX = std::abs(dx) >= std::abs(dy);
        const float stepX = std::copysign(std::min(std::abs(dx), MONSTER_WANDER_SPEED), dx);
        const float stepY = std::copysign(std::min(std::abs(dy), MONSTER_WANDER_SPEED), dy);
        // Try the other axis if the preferred step is blocked. This is not pathfinding.
        if (moveX) {
            if (!MoveMonster(monster, monster.x + stepX, monster.y) && stepY != 0.0f)
                MoveMonster(monster, monster.x, monster.y + stepY);
        }
        else {
            if (!MoveMonster(monster, monster.x, monster.y + stepY) && stepX != 0.0f)
                MoveMonster(monster, monster.x + stepX, monster.y);
        }
    }

    void ZoneMonsterController::MoveAround(MonsterState& monster) {
        if (monster.wanderPauseTicks != 0) {
            --monster.wanderPauseTicks;
            return;
        }
        float dx = monster.wanderTargetX - monster.x;
        float dy = monster.wanderTargetY - monster.y;
        if (dx * dx + dy * dy <= MONSTER_ARRIVAL_DISTANCE * MONSTER_ARRIVAL_DISTANCE) {
            bool found = false;
            for (int attempt = 0; attempt < 8; ++attempt) {
                const float offsetX = (static_cast<float>(NextWanderValue(monster) % 2001u) / 1000.0f - 1.0f) * MONSTER_WANDER_RADIUS;
                const float offsetY = (static_cast<float>(NextWanderValue(monster) % 2001u) / 1000.0f - 1.0f) * MONSTER_WANDER_RADIUS;
                const float x = monster.spawnX + offsetX, y = monster.spawnY + offsetY;
                if (offsetX * offsetX + offsetY * offsetY > MONSTER_WANDER_RADIUS * MONSTER_WANDER_RADIUS ||
                    x < area.x_min || x > area.x_max || y < area.y_min || y > area.y_max ||
                    !WorldMap::CanTraverse(monster.x, monster.y, x, y))
                    continue;
                dx = x - monster.x;
                dy = y - monster.y;
                if (dx * dx + dy * dy <= MONSTER_ARRIVAL_DISTANCE * MONSTER_ARRIVAL_DISTANCE)
                    continue;
                monster.wanderTargetX = x;
                monster.wanderTargetY = y;
                found = true;
                break;
            }
            if (!found) {
                PauseWandering(monster);
                return;
            }
        }
        const float distance = std::sqrt(dx * dx + dy * dy);
        const float scale = std::min(MONSTER_WANDER_SPEED, distance) / distance;
        if (!MoveMonster(monster, monster.x + dx * scale, monster.y + dy * scale)) {
            PauseWandering(monster);
            return;
        }
        dx = monster.wanderTargetX - monster.x;
        dy = monster.wanderTargetY - monster.y;
        if (dx * dx + dy * dy <= MONSTER_ARRIVAL_DISTANCE * MONSTER_ARRIVAL_DISTANCE)
            PauseWandering(monster);
    }
}

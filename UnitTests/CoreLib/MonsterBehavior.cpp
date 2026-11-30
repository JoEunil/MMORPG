#include <gtest/gtest.h>

#include <CoreLib/World/ZoneState.h>
#include <CoreLib/CorePerfCollector.h>
#include <CoreLib/Data/SkillData.h>
#include <CoreLib/World/WorldMap.h>
#include <CoreLib/HuntingZoneData.h>
#include "../../UnityClient/Exports/ServerData/MonsterSpawns.inc"
#include <algorithm>
#include <cmath>
#include <set>
#include <limits>

namespace Core {
    class MonsterBehaviorFixture {
    public:
        explicit MonsterBehaviorFixture(uint16_t zoneID = 1) : zone(zoneID) {}
        ZoneState zone;

        void AddMonster(const MonsterState& monster) {
            const auto index = static_cast<uint16_t>(zone.m_monsters.Size());
            zone.m_monsters.Emplace() = monster;
            zone.m_monsters.At(index).internalID = index;
            zone.m_monsters.LinkToCell(index);
        }

        void AddCharacter(const CharacterState& character) {
            const auto index = static_cast<uint16_t>(zone.m_characters.m_chars.size());
            zone.m_characters.m_InternalIDToIndex.emplace(character.zoneInternalID, index);
            zone.m_characters.m_chars.push_back(character);
        }

        void AddCaster(const CharacterState& character) {
            AddCharacter(character);
            zone.m_characters.m_sessionToIndex.emplace(character.sessionID, static_cast<uint16_t>(zone.m_characters.m_chars.size() - 1));
            zone.m_cells[character.cellY][character.cellX].charSessions.push_back(character.sessionID);
        }
        void AdvancePhaseAt(int x, int y) {
            CorePerfCollector perf{};
            struct RestorePerf {
                CorePerfCollector*& current;
                CorePerfCollector* previous;
                ~RestorePerf() { current = previous; }
            } restore{ZoneSkillProcessor::perfCollector, ZoneSkillProcessor::perfCollector};
            ZoneSkillProcessor::perfCollector = &perf;
            auto& cell = zone.m_cells[y][x];
            const auto& active = cell.activeSkills[0];
            cell.activeSkills[0].currentTick = (active.casterType == 0 ? Data::skillList : Data::monsterSkillList)[active.skillId].phases[active.currentPhase].tick;
            zone.m_skills.ProcessCellActiveSkills(cell);
        }
        void QueueMonsterHit(uint16_t index, uint16_t skillID = 0) {
            const auto& monster = zone.m_monsters.At(index);
            zone.m_cells[2][2].activeSkills.push_back({1, 0, 0, index, 0, 0, monster.x, monster.y, skillID, 1, Data::monsterSkillList[skillID].phases[1].tick, 0});
        }
        MonsterState& MonsterAt(size_t index) { return zone.m_monsters.At(index); }
        CharacterState& CharacterAt(size_t index) { return zone.m_characters.All()[index]; }
        size_t ActiveSkillCount() const { return zone.m_cells[2][2].activeSkills.size(); }
        void Update() { zone.m_monsterController.UpdateMonster(); }
        void InitializeSpawns() { zone.m_monsterController.InitializeMonster(); }
        std::span<const MonsterState> Monsters() const { return zone.m_monsters.All(); }
        const Cell& CellAt(int x, int y) const { return zone.m_cells[y][x]; }
        bool MoveTo(size_t index, float x, float y) { return zone.m_monsterController.MoveMonster(zone.m_monsters.At(index), x, y); }
        void MoveToward(MonsterState& monster, CharacterState& character) { zone.m_monsterController.MoveToward(monster, character); }
        void Skill(uint64_t session, uint8_t slot, float angle) { zone.m_skills.Skill(session, slot, angle); }
        void SkillCoolDown() { zone.m_skills.SkillCoolDown(); }
        float HomeX() const { const auto& area = CellAt(2, 2).area; return (area.x_min + area.x_max) * 0.5f; }
        float HomeY() const { const auto& area = CellAt(2, 2).area; return (area.y_min + area.y_max) * 0.5f; }

    };

    TEST(SpawnLayoutTest, StarterLayoutLeavesEntryCellsEmptyAndBuildsAllServerReferences) {
        for (uint16_t zoneID = 1; zoneID <= ZONE_COUNT; ++zoneID) {
            SCOPED_TRACE(zoneID);
            MonsterBehaviorFixture fixture(zoneID);
            fixture.InitializeSpawns();
            if (zoneID == TOWN_ZONE_ID) {
                ASSERT_TRUE(fixture.Monsters().empty());
                for (int y = 0; y < CELLS_Y; ++y)
                    for (int x = 0; x < CELLS_X; ++x)
                        EXPECT_TRUE(fixture.CellAt(x, y).monsterIndexes.empty());
                continue;
            }
            const auto& regular = Data::MONSTER_REGULAR_COUNTS[zoneID - 1];
            const auto& strong = Data::MONSTER_STRONG_COUNTS[zoneID - 1];
            const int bosses = Data::MONSTER_BOSS_COUNTS[zoneID - 1];
            const int expectedRegular[] = {0,108,116,123,132,139};
            const int expectedStrong[] = {0,12,16,20,24,28};
            const int expectedBoss[] = {0,0,0,1,0,1};
            const size_t expectedTotal = expectedRegular[zoneID - 1] + expectedStrong[zoneID - 1] + expectedBoss[zoneID - 1];
            ASSERT_EQ(fixture.Monsters().size(), expectedTotal);
            std::set<uint32_t> seen;
            int regularTotal = 0, strongTotal = 0, bossTotal = 0;
            for (int y = 0; y < 5; ++y) {
                for (int x = 0; x < 5; ++x) {
                    const auto& cell = fixture.CellAt(x, y);
                    const bool boss = x == 2 && y == 2;
                    const int slot = y * 5 + x;
                    ASSERT_EQ(cell.monsterIndexes.size(), static_cast<size_t>(boss ? bosses : regular[slot] + strong[slot]));
                    for (size_t n = 0; n < cell.monsterIndexes.size(); ++n) {
                        const auto index = cell.monsterIndexes[n];
                        ASSERT_LT(index, fixture.Monsters().size());
                        EXPECT_TRUE(seen.insert(index).second);
                        const auto& monster = fixture.Monsters()[index];
                        EXPECT_EQ(monster.internalID, index);
                        EXPECT_EQ(monster.data, &Data::GetHuntingMonsterData(zoneID, monster.data->id));
                        EXPECT_EQ(monster.hp, monster.data->maxHp);
                        EXPECT_EQ(monster.cellX, x); EXPECT_EQ(monster.cellY, y);
                        EXPECT_EQ(monster.data->id, boss ? 2 : (n < static_cast<size_t>(regular[slot]) ? 0 : 1));
                        EXPECT_FLOAT_EQ(monster.x, monster.spawnX); EXPECT_FLOAT_EQ(monster.y, monster.spawnY);
                        EXPECT_TRUE(WorldMap::CanTraverse(monster.x, monster.y, monster.x, monster.y));
                        if (boss) {
                            ++bossTotal;
                            EXPECT_FLOAT_EQ(monster.x, (cell.area.x_min + cell.area.x_max) / 2);
                            EXPECT_FLOAT_EQ(monster.y, (cell.area.y_min + cell.area.y_max) / 2);
                        } else {
                            if (monster.data->id == 0) ++regularTotal; else ++strongTotal;
                            EXPECT_GE(monster.x, cell.area.x_min + 1); EXPECT_LE(monster.x, cell.area.x_max - 1);
                            EXPECT_GE(monster.y, cell.area.y_min + 1); EXPECT_LE(monster.y, cell.area.y_max - 1);
                        }
                    }
                }
            }
            EXPECT_EQ(regularTotal, expectedRegular[zoneID - 1]);
            EXPECT_EQ(strongTotal, expectedStrong[zoneID - 1]);
            EXPECT_EQ(bossTotal, expectedBoss[zoneID - 1]);
            EXPECT_EQ(seen.size(), expectedTotal);
        }
    }

    TEST(MonsterBehaviorTest, WanderingCrossesCellsThenStopsAtItsDestination) {
        MonsterBehaviorFixture fixture;
        const float edge = fixture.CellAt(2, 2).area.x_max;
        MonsterState monster{};
        monster.Initialize(0, 0, edge - 0.1f, fixture.HomeY(), 2, 2);
        monster.wanderTargetX = edge + 0.2f;
        fixture.AddMonster(monster);
        for (int tick = 0; tick < 4; ++tick) fixture.Update();

        const auto& moved = fixture.MonsterAt(0);
        EXPECT_NEAR(moved.x, edge + 0.2f, 0.0001f);
        EXPECT_EQ(moved.behavior, MonsterBehavior::Wandering);
        EXPECT_EQ(moved.cellX, 3);
        EXPECT_TRUE(fixture.CellAt(2, 2).monsterIndexes.empty());
        EXPECT_EQ(fixture.CellAt(3, 2).monsterIndexes, std::vector<uint16_t>{0});
        EXPECT_NE(moved.dirtyBit & 0x06, 0);
        ASSERT_GE(moved.wanderPauseTicks, 10);
        const float stoppedX = moved.x;
        for (int tick = 0; tick < 5; ++tick) fixture.Update();
        EXPECT_FLOAT_EQ(fixture.MonsterAt(0).x, stoppedX);
    }

    TEST(MonsterBehaviorTest, ChaseLimitUsesFirstHitPositionAndRepeatedHitsDoNotExtendIt) {
        MonsterBehaviorFixture fixture;
        const float x = fixture.HomeX(), y = fixture.HomeY();
        const float edge = fixture.CellAt(2, 2).area.x_max;
        Data::MonsterData data(0, 100, 1, 30, 1.0f,
            {{1.0f, 0, 2, {{0, 100}, {0, 100}}}}, {0});
        data.chaseDistance = 2.0f;
        MonsterState monster{};
        monster.Initialize(0, 0, x, y, 2, 2);
        monster.data = &data;
        monster.hp = 100;
        monster.x = edge - 0.1f;
        monster.SetAggro(700);
        fixture.AddMonster(monster);
        CharacterState target{};
        target.hp = 100;
        target.zoneInternalID = 700;
        target.x = edge + 5.0f;
        target.y = y;
        fixture.AddCharacter(target);

        const float firstHitX = monster.x;
        fixture.Update();
        ASSERT_EQ(fixture.MonsterAt(0).cellX, 3);
        EXPECT_EQ(fixture.MonsterAt(0).aggro, 700u);
        for (int tick = 0; tick < 20 && fixture.MonsterAt(0).aggro != 0; ++tick) {
            fixture.MonsterAt(0).SetAggro(700);
            fixture.Update();
            EXPECT_FLOAT_EQ(fixture.MonsterAt(0).aggroX, firstHitX);
            EXPECT_LE(fixture.MonsterAt(0).x - firstHitX, data.chaseDistance);
        }
        EXPECT_EQ(fixture.MonsterAt(0).aggro, 0u);
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Returning);
        for (int tick = 0; tick < 40; ++tick) fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).cellX, 2);
        EXPECT_TRUE(fixture.CellAt(3, 2).monsterIndexes.empty());
        EXPECT_EQ(fixture.CellAt(2, 2).monsterIndexes, std::vector<uint16_t>{0});
    }

    TEST(MonsterBehaviorTest, RespawnRestoresCellMembershipWithoutLeavingDuplicateEntries) {
        MonsterBehaviorFixture fixture;
        MonsterState monster{};
        monster.Initialize(0, 0, fixture.HomeX(), fixture.HomeY(), 2, 2);
        fixture.AddMonster(monster);
        ASSERT_TRUE(fixture.MoveTo(0, fixture.CellAt(2, 2).area.x_max + 0.2f, fixture.HomeY()));
        ASSERT_EQ(fixture.MonsterAt(0).cellX, 3);
        fixture.MonsterAt(0).hp = 0;
        fixture.MonsterAt(0).respawnTick = 1;
        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).cellX, 2);
        EXPECT_TRUE(fixture.CellAt(3, 2).monsterIndexes.empty());
        EXPECT_EQ(fixture.CellAt(2, 2).monsterIndexes, std::vector<uint16_t>{0});
        EXPECT_EQ(fixture.MonsterAt(0).dirtyBit, 0x0F);
    }

    TEST(MonsterBehaviorTest, SwitchesBetweenChasingAndAttackingWithoutChangingSkillCadence) {
        MonsterBehaviorFixture fixture;
        const float x = fixture.HomeX(), y = fixture.HomeY();
        Data::MonsterData data(0, 100, 1, 30, 1.0f,
            {{1.0f, 0, 2, {{0, 2}, {0, 2}}}}, {0});
        MonsterState monster{};
        monster.Initialize(0, 42, x, y, 2, 2);
        monster.data = &data;
        monster.hp = 100;
        monster.aggro = 700;
        fixture.AddMonster(monster);
        CharacterState target{};
        target.hp = 100;
        target.zoneInternalID = 700;
        target.x = x + 5.0f;
        target.y = y;
        fixture.AddCharacter(target);

        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Chasing);
        EXPECT_NEAR(fixture.MonsterAt(0).x, x + 0.15f, 0.0001f);
        EXPECT_EQ(fixture.ActiveSkillCount(), 0u);

        fixture.CharacterAt(0).x = x + 2.0f;
        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Attacking);
        EXPECT_EQ(fixture.ActiveSkillCount(), 1u);
        EXPECT_EQ(fixture.MonsterAt(0).tick, 0u);
        EXPECT_EQ(fixture.MonsterAt(0).skillStep, 1u);
        EXPECT_NEAR(fixture.MonsterAt(0).x, x + 0.15f, 0.0001f);

        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Chasing);
        EXPECT_EQ(fixture.ActiveSkillCount(), 1u);
        EXPECT_NEAR(fixture.MonsterAt(0).x, x + 0.15f, 0.0001f);
        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Attacking);
        EXPECT_EQ(fixture.ActiveSkillCount(), 2u);
    }

    TEST(MonsterBehaviorTest, ChaseStopsAtCastRangeAndResumesWhenTargetLeaves) {
        MonsterBehaviorFixture fixture(3);
        const float x = fixture.HomeX(), y = fixture.HomeY();
        MonsterState monster{};
        monster.Initialize(Data::GetHuntingMonsterData(3, 1), 0, x, y, 2, 2);
        monster.aggro = 700;
        fixture.AddMonster(monster);
        CharacterState target{};
        target.hp = 10000;
        target.zoneInternalID = 700;
        target.x = x + 2.05f;
        target.y = y;
        fixture.AddCharacter(target);
        fixture.Update();
        EXPECT_NEAR(fixture.MonsterAt(0).x, x + .051f, .0001f);
        const auto basicDelay = monster.data->phases[0].steps[0].delayTicks;
        for (unsigned tick = 1; tick < basicDelay; ++tick) {
            fixture.Update();
            EXPECT_NEAR(fixture.MonsterAt(0).x, x + .051f, .0001f);
            EXPECT_EQ(fixture.ActiveSkillCount(), tick + 1 == basicDelay ? 1u : 0u);
        }

        fixture.CharacterAt(0).x = x + 3;
        fixture.Update();
        EXPECT_NEAR(fixture.MonsterAt(0).x, x + .231f, .0001f);
        fixture.MonsterAt(0).skillStep = 2;
        fixture.CharacterAt(0).x = fixture.MonsterAt(0).x + 1.45f;
        fixture.Update();
        const float distance = fixture.CharacterAt(0).x - fixture.MonsterAt(0).x;
        EXPECT_NEAR(distance, std::sqrt(2.0f) - .001f, .0001f);
        fixture.Update();
        EXPECT_NEAR(fixture.CharacterAt(0).x - fixture.MonsterAt(0).x, distance, .0001f);
    }

    TEST(MonsterBehaviorTest, LostTargetReturnsToWanderRadiusAndCanBeProvokedAgain) {
        MonsterBehaviorFixture fixture;
        const float x = fixture.HomeX(), y = fixture.HomeY();
        MonsterState monster{};
        monster.Initialize(0, 42, x, y, 2, 2);
        monster.x = x + 6.1f;
        monster.aggro = 999;
        monster.wanderPauseTicks = 3;
        fixture.AddMonster(monster);

        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Returning);
        EXPECT_EQ(fixture.MonsterAt(0).aggro, 0u);
        EXPECT_FLOAT_EQ(fixture.MonsterAt(0).x, x + 6.1f);
        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Returning);
        EXPECT_NEAR(fixture.MonsterAt(0).x, x + 6.025f, 0.0001f);
        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Wandering);
        EXPECT_NEAR(fixture.MonsterAt(0).x, x + 5.95f, 0.0001f);

        CharacterState target{};
        target.hp = 100;
        target.zoneInternalID = 700;
        target.x = x + 11.0f;
        target.y = y;
        fixture.AddCharacter(target);
        fixture.MonsterAt(0).x = x + 8.0f;
        fixture.MonsterAt(0).aggro = 999;
        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Returning);
        fixture.MonsterAt(0).aggro = 700;
        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Chasing);
        EXPECT_NEAR(fixture.MonsterAt(0).x, x + 8.15f, 0.0001f);
    }

    TEST(MonsterBehaviorTest, PhaseChangeResetsSkillPatternAndDeathWaitsForRespawn) {
        MonsterBehaviorFixture fixture;
        const float x = fixture.HomeX(), y = fixture.HomeY();
        Data::MonsterData data(2, 100, 1, 3, 0.6f,
            {{1.0f, 0, 2, {{3, 5}, {4, 5}}},
             {0.5f, 0, 2, {{4, 2}, {3, 2}}}}, {0});
        MonsterState monster{};
        monster.Initialize(2, 42, x, y, 2, 2);
        monster.data = &data;
        monster.hp = 99;
        monster.aggro = 700;
        monster.tick = 5;
        monster.skillStep = 1;
        fixture.AddMonster(monster);
        CharacterState target{};
        target.hp = 100;
        target.zoneInternalID = 700;
        target.x = x + 5.0f;
        target.y = y;
        fixture.AddCharacter(target);

        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).phase, 1);
        EXPECT_EQ(fixture.MonsterAt(0).skillStep, 0);
        EXPECT_EQ(fixture.MonsterAt(0).tick, 0u);
        EXPECT_EQ(fixture.ActiveSkillCount(), 0u);
        EXPECT_FLOAT_EQ(fixture.MonsterAt(0).x, x);
        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Chasing);
        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Attacking);
        ASSERT_EQ(fixture.ActiveSkillCount(), 1u);
        EXPECT_EQ(fixture.CellAt(2, 2).activeSkills[0].skillId, 4);

        fixture.MonsterAt(0).hp = 0;
        fixture.MonsterAt(0).respawnTick = 2;
        const auto aggroTick = fixture.MonsterAt(0).aggroTick;
        const auto deathX = fixture.MonsterAt(0).x;
        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Dead);
        EXPECT_EQ(fixture.MonsterAt(0).respawnTick, 1u);
        EXPECT_EQ(fixture.MonsterAt(0).aggroTick, aggroTick);
        EXPECT_FLOAT_EQ(fixture.MonsterAt(0).x, deathX);
        EXPECT_EQ(fixture.ActiveSkillCount(), 1u);
        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Wandering);
        EXPECT_EQ(fixture.MonsterAt(0).hp, 100);
        EXPECT_EQ(fixture.MonsterAt(0).phase, 0);
        EXPECT_EQ(fixture.MonsterAt(0).skillStep, 0);
        EXPECT_EQ(fixture.MonsterAt(0).tick, 0u);
        EXPECT_EQ(fixture.MonsterAt(0).aggro, 0u);
        EXPECT_FLOAT_EQ(fixture.MonsterAt(0).x, x);
        EXPECT_EQ(fixture.ActiveSkillCount(), 1u);
    }

    TEST(MonsterBehaviorTest, WandersWithinHomeAtScaledSpeedWithIdleVarianceAndRespawnReset) {
        MonsterBehaviorFixture fixture;
        const auto& area = fixture.CellAt(2, 2).area;
        constexpr size_t count = 16;
        constexpr float speedPerTick = 0.075f;
        for (uint16_t id = 0; id < count; ++id) {
            MonsterState monster{};
            monster.Initialize(0, id, fixture.HomeX(), fixture.HomeY(), 2, 2);
            fixture.AddMonster(monster);
        }
        const uint32_t firstMonsterSeed = fixture.MonsterAt(0).wanderSeed;

        uint32_t idleTicks = 0;
        std::set<std::pair<int, int>> finalPositions;
        for (int tick = 0; tick < 100; ++tick) {
            float previousX[count];
            float previousY[count];
            for (size_t index = 0; index < count; ++index) {
                previousX[index] = fixture.MonsterAt(index).x;
                previousY[index] = fixture.MonsterAt(index).y;
            }
            fixture.Update();
            for (size_t index = 0; index < count; ++index) {
                auto& monster = fixture.MonsterAt(index);
                const float distance = std::hypot(monster.x - previousX[index], monster.y - previousY[index]);
                EXPECT_LE(distance, speedPerTick + 0.0001f);
                if (distance == 0.0f) ++idleTicks;
                EXPECT_LE(std::abs(monster.x - monster.spawnX), 6.0f);
                EXPECT_LE(std::abs(monster.y - monster.spawnY), 6.0f);
                EXPECT_GE(monster.x, area.x_min);
                EXPECT_LE(monster.x, area.x_max);
                EXPECT_GE(monster.y, area.y_min);
                EXPECT_LE(monster.y, area.y_max);
            }
        }

        for (size_t index = 0; index < count; ++index) {
            const auto& monster = fixture.MonsterAt(index);
            finalPositions.emplace(static_cast<int>(std::lround(monster.x * 100.0f)),
                static_cast<int>(std::lround(monster.y * 100.0f)));
        }
        EXPECT_GT(idleTicks, count * 4);
        EXPECT_GT(finalPositions.size(), 1u);

        auto& respawn = fixture.MonsterAt(0);
        respawn.wanderSeed ^= 0x12345678u;
        respawn.wanderTargetX += 5.0f;
        respawn.wanderPauseTicks = 4;
        respawn.hp = 0;
        respawn.respawnTick = 1;
        fixture.Update();
        EXPECT_EQ(respawn.wanderSeed, firstMonsterSeed);
        EXPECT_FLOAT_EQ(respawn.wanderTargetX, respawn.spawnX);
        EXPECT_FLOAT_EQ(respawn.wanderTargetY, respawn.spawnY);
        EXPECT_EQ(respawn.wanderPauseTicks, 0);
        EXPECT_FLOAT_EQ(respawn.x, respawn.spawnX);
        EXPECT_FLOAT_EQ(respawn.y, respawn.spawnY);
        EXPECT_EQ(respawn.cellX, 2);
        EXPECT_EQ(respawn.cellY, 2);
        EXPECT_EQ(respawn.dirtyBit, 0x0F);
    }

    TEST(MonsterBehaviorTest, AggroTicksAdvanceOnceAndClearOnTimeoutOrMissingTarget) {
        MonsterBehaviorFixture fixture;
        const float x = fixture.HomeX(), y = fixture.HomeY();
        Data::MonsterData timeoutData(0, 100, 1, 30, 1.0f,
            {{1.0f, 0, 2, {{0, 100}, {0, 100}}}}, {0});
        timeoutData.aggroTimeOut = 3;

        MonsterState monster{};
        monster.Initialize(0, 42, x, y, 2, 2);
        monster.data = &timeoutData;
        monster.hp = 100;
        monster.aggro = 700;
        fixture.AddMonster(monster);

        CharacterState target{};
        target.hp = 100;
        target.zoneInternalID = 700;
        target.x = x + 5.0f;
        target.y = y;
        fixture.AddCharacter(target);

        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).aggro, 700u);
        EXPECT_EQ(fixture.MonsterAt(0).aggroTick, 1u);
        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).aggroTick, 2u);
        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).aggro, 0u);
        EXPECT_EQ(fixture.MonsterAt(0).aggroTick, 0u);
        EXPECT_EQ(fixture.MonsterAt(0).behavior, MonsterBehavior::Wandering);

        Data::MonsterData strongData(1, 100, 1, 30, 1.2f,
            {{1.0f, 0, 2, {{0, 100}, {0, 100}}}}, {0});
        auto& strong = fixture.MonsterAt(0);
        strong.data = &strongData;
        strong.x = x;
        strong.y = y;
        strong.aggro = 700;
        fixture.MoveToward(strong, target);
        EXPECT_NEAR(strong.x, x + 0.18f, 0.0001f);
        const float cellEdge = fixture.CellAt(2, 2).area.x_max;
        strong.x = cellEdge - 0.1f;
        strong.aggro = 0;
        strong.SetAggro(700);
        target.x = cellEdge + 20.0f;
        fixture.MoveToward(strong, target);
        EXPECT_NEAR(strong.x, cellEdge + 0.08f, 0.0001f);
        EXPECT_EQ(strong.aggro, 700u);
        EXPECT_EQ(strong.aggroTick, 0u);
        EXPECT_EQ(strong.cellX, 3);
        EXPECT_TRUE(fixture.CellAt(2, 2).monsterIndexes.empty());
        EXPECT_EQ(fixture.CellAt(3, 2).monsterIndexes, std::vector<uint16_t>{strong.internalID});

        MonsterBehaviorFixture bossFixture;
        Data::MonsterData bossData(2, 100, 1, 30, 0.6f,
            {{1.0f, 0, 2, {{0, 2}, {0, 2}}}}, {0});
        MonsterState boss{};
        boss.Initialize(2, 7, x, y, 2, 2);
        boss.data = &bossData;
        boss.hp = 100;
        boss.aggro = 700;
        bossFixture.AddMonster(boss);
        target.x = x + 5.0f;
        bossFixture.AddCharacter(target);
        bossFixture.Update();
        EXPECT_EQ(bossFixture.ActiveSkillCount(), 0u);
        bossFixture.Update();
        EXPECT_EQ(bossFixture.ActiveSkillCount(), 1u);
        bossFixture.Update();
        EXPECT_EQ(bossFixture.ActiveSkillCount(), 1u);
        bossFixture.Update();
        EXPECT_EQ(bossFixture.ActiveSkillCount(), 2u);
        bossFixture.MonsterAt(0).hp = 0;
        bossFixture.MonsterAt(0).respawnTick = 2;
        const auto deadAggroTicks = bossFixture.MonsterAt(0).aggroTick;
        bossFixture.Update();
        EXPECT_EQ(bossFixture.MonsterAt(0).aggroTick, deadAggroTicks);

        timeoutData.aggroTimeOut = 100;
        fixture.MonsterAt(0).aggro = 999;
        fixture.MonsterAt(0).aggroTick = 7;
        fixture.Update();
        EXPECT_EQ(fixture.MonsterAt(0).aggro, 0u);
        EXPECT_EQ(fixture.MonsterAt(0).aggroTick, 0u);

        MonsterBehaviorFixture rangeFixture;
        Data::MonsterData regularData(0, 100, 1, 30, 1.0f,
            {{1.0f, 0, 2, {{0, 100}, {0, 100}}}}, {0});
        MonsterState regular{};
        regular.Initialize(0, 42, x, y, 2, 2);
        regular.data = &regularData;
        regular.hp = 100;
        regular.aggro = 701;
        regular.tick = 100;
        rangeFixture.AddMonster(regular);
        CharacterState justOutside{};
        justOutside.hp = 100;
        justOutside.zoneInternalID = 701;
        justOutside.x = x + 1.682f;
        justOutside.y = y + 1.987f;
        rangeFixture.AddCharacter(justOutside);

        rangeFixture.Update();
        EXPECT_EQ(rangeFixture.ActiveSkillCount(), 0u);
        EXPECT_FLOAT_EQ(rangeFixture.MonsterAt(0).x, x);
        EXPECT_NEAR(rangeFixture.MonsterAt(0).y, y + 0.15f, 0.0001f);

        CharacterState circleBoundary{};
        circleBoundary.hp = 100;
        circleBoundary.zoneInternalID = 702;
        circleBoundary.x = x + 2.0f;
        circleBoundary.y = rangeFixture.MonsterAt(0).y;
        rangeFixture.AddCharacter(circleBoundary);
        rangeFixture.MonsterAt(0).aggro = 702;
        rangeFixture.MonsterAt(0).tick = 100;
        rangeFixture.Update();
        ASSERT_EQ(rangeFixture.ActiveSkillCount(), 1u);
        const auto& skillZero = rangeFixture.CellAt(2, 2).activeSkills[0];
        EXPECT_EQ(skillZero.skillId, 0u);
        EXPECT_FLOAT_EQ(skillZero.x, rangeFixture.MonsterAt(0).x);
        EXPECT_FLOAT_EQ(skillZero.y, rangeFixture.MonsterAt(0).y);

        Data::MonsterData skillOneData(1, 100, 1, 30, 1.2f,
            {{1.0f, 0, 2, {{1, 100}, {1, 100}}}}, {1});
        MonsterState strongCaster{};
        strongCaster.Initialize(1, 43, x + 10.0f, y + 10.0f, 2, 2);
        strongCaster.data = &skillOneData;
        strongCaster.hp = 100;
        strongCaster.aggro = 703;
        strongCaster.tick = 100;
        rangeFixture.AddMonster(strongCaster);
        CharacterState insideSkillOneRange{};
        insideSkillOneRange.hp = 100;
        insideSkillOneRange.zoneInternalID = 703;
        insideSkillOneRange.x = x + 11.682f;
        insideSkillOneRange.y = y + 11.987f;
        rangeFixture.AddCharacter(insideSkillOneRange);
        rangeFixture.Update();
        EXPECT_EQ(rangeFixture.ActiveSkillCount(), 1u);
        EXPECT_EQ(rangeFixture.MonsterAt(1).behavior, MonsterBehavior::Chasing);
        auto& nearby = rangeFixture.CharacterAt(2);
        nearby.x = rangeFixture.MonsterAt(1).x + 0.8f;
        nearby.y = rangeFixture.MonsterAt(1).y + 0.8f;
        rangeFixture.Update();
        ASSERT_EQ(rangeFixture.ActiveSkillCount(), 2u);
        const auto& skillOne = rangeFixture.CellAt(2, 2).activeSkills[1];
        EXPECT_EQ(skillOne.skillId, 1u);
        EXPECT_FLOAT_EQ(skillOne.x, rangeFixture.MonsterAt(1).x);
        EXPECT_FLOAT_EQ(skillOne.y, rangeFixture.MonsterAt(1).y);
    }

    TEST(PlayerSkillAim, CapturesAngleAndRejectsInvalidBeforeSpendingMana) {
        MonsterBehaviorFixture fixture;
        CharacterState caster{};
        caster.sessionID = 91;
        caster.zoneInternalID = 701;
        caster.hp = caster.mp = 10000;
        caster.attack = 1;
        caster.skillSlotCnt = 3;
        caster.skillSlot = {{0, 0}, {1, 0}, {2, 0}};
        caster.cellX = caster.cellY = 2;
        caster.x = fixture.HomeX();
        caster.y = fixture.HomeY();
        fixture.AddCaster(caster);
        const auto before = fixture.CharacterAt(0).mp;
        for (const float angle : { -1.0f, 360.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() })
            fixture.Skill(91, 2, angle);
        EXPECT_EQ(fixture.CharacterAt(0).mp, before);
        EXPECT_EQ(fixture.ActiveSkillCount(), 0u);
        fixture.Skill(91, 2, 37.5f);
        ASSERT_EQ(fixture.ActiveSkillCount(), 1u);
        EXPECT_EQ(fixture.CharacterAt(0).mp, before - Data::skillList[2].mana);
        EXPECT_FLOAT_EQ(fixture.CellAt(2, 2).activeSkills[0].aimAngle, 37.5f);
        fixture.CharacterAt(0).dir = 2;
        fixture.CharacterAt(0).x += 0.5f;
        // Resolve only the charging phase; facing changes cannot redirect an existing cast.
        ASSERT_EQ(Data::skillList[2].phases[0].actionID, Data::SkillActionType::Charging);
        fixture.AdvancePhaseAt(2, 2);
        EXPECT_FLOAT_EQ(fixture.CellAt(2, 2).activeSkills[0].aimAngle, 37.5f);
        ASSERT_EQ(fixture.CellAt(2, 2).actionResults.size(), 1u);
        EXPECT_FLOAT_EQ(fixture.CellAt(2, 2).actionResults[0].aimAngle, 37.5f);
        EXPECT_FLOAT_EQ(fixture.CellAt(2, 2).actionResults[0].x, fixture.CharacterAt(0).x);
        EXPECT_EQ(fixture.CharacterAt(0).dir, 2);

        const float radians = 37.5f * 3.14159265358979323846f / 180.0f;
        const float fx = std::sin(radians), fy = std::cos(radians);
        MonsterState inside{};
        inside.hp = 10000;
        inside.cellX = inside.cellY = 2;
        inside.x = fixture.CharacterAt(0).x + fx * 6;
        inside.y = fixture.CharacterAt(0).y + fy * 6;
        fixture.AddMonster(inside);
        MonsterState outside = inside;
        outside.x += fy * 3;
        outside.y -= fx * 3;
        fixture.AddMonster(outside);
        fixture.AdvancePhaseAt(2, 2);
        EXPECT_EQ(fixture.MonsterAt(0).hp, 10000 - Data::skillList[2].phases[1].attack);
        EXPECT_EQ(fixture.MonsterAt(1).hp, 10000);
        EXPECT_EQ(fixture.ActiveSkillCount(), 0u);
        ASSERT_EQ(fixture.CellAt(2, 2).actionResults.size(), 2u);
        EXPECT_FLOAT_EQ(fixture.CellAt(2, 2).actionResults[1].aimAngle, 37.5f);
        EXPECT_FLOAT_EQ(fixture.CellAt(2, 2).actionResults[1].x, fixture.CharacterAt(0).x);
    }

    TEST(MonsterBehaviorTest, RegionalElitesUseDistinctNonOverlappingAttackPatterns) {
        const uint16_t expected[5][4] = {
            {0, 0, 1, 0}, {0, 0, 2, 0}, {0, 0, 5, 0}, {0, 0, 6, 0}, {0, 2, 7, 0},
        };
        for (uint16_t zone = 2; zone <= 6; ++zone) {
            SCOPED_TRACE(zone);
            const auto& phase = Data::GetHuntingMonsterData(zone, 1).phases[0];
            ASSERT_EQ(phase.stepCnt, 4);
            for (size_t step = 0; step < phase.stepCnt; ++step) {
                const auto skill = phase.steps[step].skillID;
                ASSERT_EQ(skill, expected[zone - 2][step]);
                if (skill == 0) continue;
                const auto& hit = Data::monsterSkillList[skill].phases[1];
                EXPECT_GT(phase.steps[(step + 1) % phase.stepCnt].delayTicks, hit.tick);
                EXPECT_GT(hit.attack, 0u);
                EXPECT_TRUE(hit.range.InRange(0, 0, 0, 0, 1));
                EXPECT_FALSE(hit.range.InRange(0, 0, 0, 0, hit.range.range1 + .1f));
            }
        }
        EXPECT_EQ(Data::monsterSkillList[5].phases[1].range.type, Data::SkillRangeType::Circle);
        EXPECT_EQ(Data::monsterSkillList[6].phases[1].range.type, Data::SkillRangeType::Rectangle);
        EXPECT_EQ(Data::monsterSkillList[7].phases[1].range.type, Data::SkillRangeType::Circle);
    }

    TEST(MonsterBehaviorTest, QuarrySlamDamagesOnlyTargetsInFrontAtImpact) {
        MonsterBehaviorFixture fixture(3);
        const float x = fixture.HomeX(), y = fixture.HomeY();
        const auto& data = Data::GetHuntingMonsterData(3, 1);
        ASSERT_EQ(data.phases[0].steps[2].skillID, 2);
        EXPECT_EQ(Data::GetHuntingMonsterData(2, 1).phases[0].steps[2].skillID, 1);
        EXPECT_EQ(Data::GetHuntingMonsterData(4, 1).phases[0].steps[2].skillID, 5);

        auto addTarget = [&](uint16_t id, float dx, float dy) {
            CharacterState player{};
            player.sessionID = id;
            player.zoneInternalID = id;
            player.hp = player.maxHp = 10000;
            player.x = x + dx;
            player.y = y + dy;
            player.cellX = player.cellY = 2;
            fixture.AddCaster(player);
        };
        addTarget(1, 0, 1);
        addTarget(2, 1.5f, 3);
        addTarget(3, 0, -1);
        addTarget(4, 0, 5.5f);

        MonsterState monster{};
        monster.Initialize(data, 0, x, y, 2, 2);
        monster.dir = 0;
        monster.aggro = 1;
        monster.skillStep = 2;
        monster.tick = data.phases[0].steps[2].delayTicks;
        fixture.AddMonster(monster);
        fixture.Update();
        ASSERT_EQ(fixture.ActiveSkillCount(), 1u);
        fixture.AdvancePhaseAt(2, 2);
        EXPECT_EQ(fixture.CharacterAt(0).hp, 10000);
        fixture.AdvancePhaseAt(2, 2);
        EXPECT_EQ(fixture.CharacterAt(0).hp, 8680);
        for (size_t i = 1; i < 4; ++i)
            EXPECT_EQ(fixture.CharacterAt(i).hp, 10000);
        const auto& actions = fixture.CellAt(2, 2).actionResults;
        ASSERT_EQ(actions.size(), 2u);
        EXPECT_EQ(actions[0].skilIId, 2u);
        EXPECT_EQ(actions[0].skillPhase, 0u);
        EXPECT_EQ(actions[1].skillPhase, 1u);
        EXPECT_FLOAT_EQ(actions[0].aimAngle, 0);
    }

    TEST(ParryCombat, RequestsUseCurrentCooldownInsteadOfRequestHistory) {
        MonsterBehaviorFixture fixture;
        CharacterState player{};
        player.sessionID = 91;
        player.zoneInternalID = 701;
        player.hp = player.maxHp = 100;
        player.cellX = player.cellY = 2;
        player.x = fixture.HomeX(); player.y = fixture.HomeY();
        fixture.AddCaster(player);
        const ParryRequestBody request{10, 1};
        const auto accepted = fixture.zone.Parry(player.sessionID, request);
        ASSERT_EQ(accepted.status, static_cast<uint8_t>(ParryStatus::Accepted));
        const auto repeated = fixture.zone.Parry(player.sessionID, request);
        EXPECT_EQ(repeated.status, static_cast<uint8_t>(ParryStatus::Cooldown));
        EXPECT_EQ(repeated.requestID, request.requestID);
        EXPECT_EQ(repeated.ownershipEpoch, request.ownershipEpoch);
        EXPECT_EQ(repeated.cooldownRemainingTicks, Data::parryCooldownTicks);
        EXPECT_EQ(fixture.CellAt(2, 2).actionResults.size(), 1u);
        for (uint32_t tick = 0; tick < Data::parryCooldownTicks; ++tick) fixture.SkillCoolDown();
        EXPECT_EQ(fixture.zone.Parry(player.sessionID, request).status, static_cast<uint8_t>(ParryStatus::Accepted));
        for (uint32_t tick = 0; tick < Data::parryCooldownTicks; ++tick) fixture.SkillCoolDown();
        EXPECT_EQ(fixture.zone.Parry(player.sessionID, {1, 1}).status, static_cast<uint8_t>(ParryStatus::Accepted));
        fixture.CharacterAt(0).hp = 0;
        EXPECT_EQ(fixture.zone.Parry(player.sessionID, request).status, static_cast<uint8_t>(ParryStatus::Dead));
        EXPECT_EQ(fixture.CellAt(2, 2).actionResults.size(), 3u);
    }

    TEST(ParryCombat, OneChargeBlocksOnePositiveHitAndExpiresAtFiveTicks) {
        MonsterBehaviorFixture fixture;
        CharacterState player{};
        player.sessionID = 91;
        player.zoneInternalID = 701;
        player.hp = player.maxHp = 10000;
        player.cellX = player.cellY = 2;
        player.x = fixture.HomeX(); player.y = fixture.HomeY();
        player.parryWindowTicks = Data::parryWindowTicks;
        player.parryCooldownTicks = Data::parryCooldownTicks;
        fixture.AddCaster(player);
        MonsterState monster{};
        monster.Initialize(0, 0, player.x, player.y, 2, 2);
        monster.hp = 10000;
        fixture.AddMonster(monster);
        // A basic attack damages normally and leaves the charge for a telegraphed skill.
        fixture.QueueMonsterHit(0);
        fixture.AdvancePhaseAt(2, 2);
        const int basicDamage = monster.data->attack * Data::monsterSkillList[0].phases[1].attack;
        EXPECT_EQ(fixture.CharacterAt(0).hp, 10000 - basicDamage);
        EXPECT_EQ(fixture.CharacterAt(0).parryWindowTicks, 5u);
        EXPECT_EQ(fixture.CharacterAt(0).parryCooldownTicks, 60u);
        EXPECT_EQ(std::count_if(fixture.CellAt(2, 2).actionResults.begin(), fixture.CellAt(2, 2).actionResults.end(),
            [](const ActionResult& action) { return action.skilIId == Data::parrySkillID && action.skillPhase == 1; }), 0);
        fixture.QueueMonsterHit(0, 1);
        fixture.QueueMonsterHit(0, 1);
        fixture.AdvancePhaseAt(2, 2);
        const int damage = monster.data->attack * Data::monsterSkillList[1].phases[1].attack;
        EXPECT_EQ(fixture.CharacterAt(0).hp, 10000 - basicDamage - damage);
        EXPECT_EQ(fixture.CharacterAt(0).parryWindowTicks, 0u);
        EXPECT_EQ(fixture.CharacterAt(0).parryCooldownTicks, 60u);
        EXPECT_EQ(std::count_if(fixture.CellAt(2, 2).actionResults.begin(), fixture.CellAt(2, 2).actionResults.end(),
            [](const ActionResult& action) { return action.skilIId == Data::parrySkillID && action.skillPhase == 1; }), 1);

        auto zeroDamage = *monster.data;
        zeroDamage.attack = 0;
        fixture.MonsterAt(0).data = &zeroDamage;
        fixture.CharacterAt(0).parryWindowTicks = 5;
        fixture.QueueMonsterHit(0, 1);
        fixture.AdvancePhaseAt(2, 2);
        EXPECT_EQ(fixture.CharacterAt(0).parryWindowTicks, 5u);
        for (int i = 0; i < 4; ++i) fixture.SkillCoolDown();
        EXPECT_EQ(fixture.CharacterAt(0).parryWindowTicks, 1u);
        fixture.SkillCoolDown();
        EXPECT_EQ(fixture.CharacterAt(0).parryWindowTicks, 0u);
        EXPECT_EQ(fixture.CharacterAt(0).parryCooldownTicks, 55u);
        for (int i = 0; i < 55; ++i) fixture.SkillCoolDown();
        EXPECT_EQ(fixture.CharacterAt(0).parryCooldownTicks, 0u);
        fixture.CharacterAt(0).hp = 0;
        fixture.CharacterAt(0).parryWindowTicks = 5;
        fixture.CharacterAt(0).parryCooldownTicks = 60;
        fixture.SkillCoolDown();
        EXPECT_EQ(fixture.CharacterAt(0).parryWindowTicks, 0u);
        EXPECT_EQ(fixture.CharacterAt(0).parryCooldownTicks, 59u);
    }
}

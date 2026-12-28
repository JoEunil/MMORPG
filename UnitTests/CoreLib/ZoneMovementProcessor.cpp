#include <gtest/gtest.h>

#include <cstdint>
import <utility>;
import <vector>;

import Core.World.Cell;
import Core.World.Character.Movement;
import Core.World.Character.State;
import Core.World.Config;
import Core.World.Storage.Character;

namespace {
    constexpr uint64_t SESSION_ID = 1;

    class ZoneMovementProcessorTest : public ::testing::Test {
    protected:
        void SetUp() override {
            Core::ZoneInit(area, Core::TOWN_ZONE_ID);
            Core::CellInit(cells, area);
        }

        Core::CharacterState& AddCharacter(int hp) {
            Core::CharacterState character{};
            character.sessionID = SESSION_ID;
            character.zoneInternalID = 1;
            character.hp = hp;
            character.x = Core::TOWN_SPAWN_X;
            character.y = Core::TOWN_SPAWN_Y;
            character.moveBudget = 1.0f;
            EXPECT_TRUE(characters.Register(std::move(character)));
            return characters.AtSession(SESSION_ID);
        }

        Core::ZoneCells cells{};
        Core::ZoneArea area{};
        Core::ZoneCharacterStorage characters{cells, area};
        std::vector<std::pair<uint64_t, uint16_t>> cheats;
        Core::ZoneMovementProcessor movement{area, characters, cheats};
    };
}

TEST_F(ZoneMovementProcessorTest, MovesLivingCharacter) {
    const auto& character = AddCharacter(1);

    movement.Move(SESSION_ID, 1, Core::TOWN_SPAWN_X + 0.1f, Core::TOWN_SPAWN_Y);

    EXPECT_FLOAT_EQ(character.x, Core::TOWN_SPAWN_X + 0.1f);
    EXPECT_EQ(character.dir, 1);
}

TEST_F(ZoneMovementProcessorTest, IgnoresInputFromDeadCharacter) {
    const auto& character = AddCharacter(0);

    movement.Move(SESSION_ID, 1, Core::TOWN_SPAWN_X + 0.1f, Core::TOWN_SPAWN_Y);

    EXPECT_FLOAT_EQ(character.x, Core::TOWN_SPAWN_X);
    EXPECT_FLOAT_EQ(character.y, Core::TOWN_SPAWN_Y);
    EXPECT_EQ(character.dir, 0);
    EXPECT_EQ(character.dirtyBit, 0u);
    EXPECT_TRUE(cheats.empty()); // 사망 직전에 보낸 입력도 늦게 도착할 수 있다.
}

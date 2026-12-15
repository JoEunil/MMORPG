#include <gtest/gtest.h>
import <iostream>;
import <filesystem>;

import Core.Data.Item;
import Core.Data.Growth;
import Core.Data.Skill;
import Core.Data.HuntingZone;
import Core.Data.Monster;

int main(int argc, char** argv) {
    try {
        const auto dataDirectory = std::filesystem::absolute(argv[0]).parent_path() / "Data";
        Data::InitializeItemData(dataDirectory / "Items");
        Data::InitializeGrowthData(dataDirectory / "Growth/Growth.csv");
        Data::InitializeSkillData(dataDirectory / "Skills");
        Data::InitializeMonsterData(dataDirectory / "Monsters");
        Data::InitializeHuntingData(dataDirectory / "Monsters");
    }
    catch (const std::exception& error) {
        std::cerr << "Game data load failed: " << error.what() << '\n';
        return 1;
    }
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

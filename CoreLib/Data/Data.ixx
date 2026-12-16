module;

export module Core.Data;
import <filesystem>;

import Core.Data.Growth;
import Core.Data.HuntingZone;
import Core.Data.Item;
import Core.Data.Skill;

export namespace Data {
    struct GameData {
        const ItemTable items;
        const GrowthTable growth;
        const SkillTable skills;
        const HuntingTable hunting;

        explicit GameData(const std::filesystem::path& directory)
            : items(directory / "Items")
            , growth(LoadGrowthTable(directory / "Growth/Growth.csv"))
            , skills(directory / "Skills")
            , hunting(directory / "Monsters", skills) {}

        GameData(const GameData&) = delete;
        GameData& operator=(const GameData&) = delete;
    };
}

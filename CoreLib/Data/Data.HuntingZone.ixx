module;
#include <cstdint>

export module Core.Data.HuntingZone;
import <array>;
import <filesystem>;
import <string>;
import <vector>;

import Core.Data.Monster;
import Core.Data.Skill;

export namespace Data {
    struct HuntingZoneData {
        uint16_t zoneID;
        std::string label;
        uint16_t minLevel, maxLevel;
        uint32_t regularHp, strongHp, bossHp;
        uint32_t regularAttack, strongAttack, bossAttack;
        uint32_t regularExp, strongExp, bossExp;
        uint64_t regularGold, strongGold;
    };

    struct HuntingSpecies {
        uint16_t id, zone, monsterType;
        std::string name;
    };

    class HuntingTable {
        std::vector<HuntingZoneData> zones;
        std::vector<std::array<MonsterData, 3>> zoneMonsters;
        std::vector<HuntingSpecies> species;
        std::vector<std::array<uint16_t, 3>> speciesIDs;

    public:
        HuntingTable(const std::filesystem::path& directory, const SkillTable& skills);
        uint16_t HuntingSpeciesID(uint16_t zone, uint16_t archetype) const;
        const MonsterData& GetHuntingMonsterData(uint16_t zoneID, uint16_t monsterType) const;
    };
}

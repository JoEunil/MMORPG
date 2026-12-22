module;
#include <cstddef>
#include <cstdint>

export module Core.Data.HuntingZone;
import <array>;
import <filesystem>;
import <vector>;

import Core.Data.Monster;
import Core.Data.Skill;

export namespace Data {
    class HuntingTable {
    public:
        HuntingTable(const std::filesystem::path& directory, const SkillTable& skills);
        uint16_t HuntingSpeciesID(uint16_t zoneID, uint16_t monsterType) const;
        const MonsterData& GetHuntingMonsterData(uint16_t zoneID, uint16_t monsterType) const;

    private:
        struct ZoneMonsters {
            std::array<MonsterData, MONSTER_ARCHETYPE_COUNT> monsters;
            std::array<uint16_t, MONSTER_ARCHETYPE_COUNT> speciesIDs{};
            std::array<bool, MONSTER_ARCHETYPE_COUNT> available{};
        };
        std::vector<ZoneMonsters> zones; // 인덱스는 zoneID - 1. 몬스터가 없는 마을도 한 칸을 차지한다.

        void LoadZones(const std::filesystem::path& path, const std::vector<MonsterData>& baseMonsters, std::size_t monsterSkillCount);
        void ApplySkillOverrides(const std::filesystem::path& path, std::size_t monsterSkillCount);
        void LoadSpecies(const std::filesystem::path& path);
        bool HasMonster(uint16_t zoneID, uint16_t monsterType) const;
    };
}

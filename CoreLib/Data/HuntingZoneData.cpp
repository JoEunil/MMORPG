module;
#include <cstddef>
#include <cstdint>

module Core.Data.HuntingZone;
import <algorithm>;
import <array>;
import <set>;
import <stdexcept>;
import <tuple>;
import <vector>;
import <filesystem>;

import Core.Data.CsvReader;
import Core.Data.Growth;
import Core.Data.Monster;
import Core.Data.Skill;
import Core.World.Config;

namespace Data {
    namespace {
        struct ArchetypeStats {
            uint32_t hp = 0;
            uint32_t attack = 0;
            uint32_t exp = 0;
            uint64_t gold = 0;
        };

        struct ZoneStats {
            uint16_t minLevel = 0;
            uint16_t maxLevel = 0;
            std::array<ArchetypeStats, MONSTER_ARCHETYPE_COUNT> monsters;
        };

        constexpr std::size_t Index(MonsterArchetype type) {
            return static_cast<std::size_t>(type);
        }

        ZoneStats ReadZoneStats(const CsvReader& csv) {
            ZoneStats zone{.minLevel = csv.GetUnsigned<uint16_t>("minLevel"), .maxLevel = csv.GetUnsigned<uint16_t>("maxLevel")};
            zone.monsters[Index(MonsterArchetype::Regular)] = ArchetypeStats{
                .hp = csv.GetUnsigned<uint32_t>("regularHp"),
                .attack = csv.GetUnsigned<uint32_t>("regularAttack"),
                .exp = csv.GetUnsigned<uint32_t>("regularExp"),
                .gold = csv.GetUnsigned<uint64_t>("regularGold")
            };
            zone.monsters[Index(MonsterArchetype::Strong)] = ArchetypeStats{
                .hp = csv.GetUnsigned<uint32_t>("strongHp"),
                .attack = csv.GetUnsigned<uint32_t>("strongAttack"),
                .exp = csv.GetUnsigned<uint32_t>("strongExp"),
                .gold = csv.GetUnsigned<uint64_t>("strongGold")
            };
            // 보스는 골드를 주지 않는다.
            zone.monsters[Index(MonsterArchetype::Boss)] = ArchetypeStats{
                .hp = csv.GetUnsigned<uint32_t>("bossHp"),
                .attack = csv.GetUnsigned<uint32_t>("bossAttack"),
                .exp = csv.GetUnsigned<uint32_t>("bossExp")
            };
            return zone;
        }

        bool IsEmpty(const ArchetypeStats& stats) {
            return stats.hp == 0 && stats.attack == 0 && stats.exp == 0 && stats.gold == 0;
        }

        bool IsValidTownStats(const ZoneStats& zone) {
            return zone.minLevel == 0 && zone.maxLevel == 0 && std::ranges::all_of(zone.monsters, IsEmpty);
        }

        // 일반·강한 몬스터는 반드시 있고, 보스는 HP가 0이면 없는 것으로 본다.
        bool IsValidHuntingStats(const ZoneStats& zone) {
            const auto& regular = zone.monsters[Index(MonsterArchetype::Regular)];
            const auto& strong = zone.monsters[Index(MonsterArchetype::Strong)];
            const auto& boss = zone.monsters[Index(MonsterArchetype::Boss)];
            return zone.minLevel > 0 && zone.minLevel <= zone.maxLevel && zone.maxLevel <= growthMaxLevel
                && regular.hp > 0 && regular.attack > 0
                && strong.hp > 0 && strong.attack > 0
                && (boss.hp == 0 ? IsEmpty(boss) : boss.attack > 0)
                && std::ranges::all_of(zone.monsters, [](const ArchetypeStats& stats) { return FitsInt32(stats.hp); });
        }

        void ApplyZoneStats(MonsterData& monster, const ArchetypeStats& stats) {
            monster.maxHp = stats.hp;
            monster.attack = stats.attack;
            monster.reward = Reward{.exp = stats.exp, .gold = stats.gold};
            for (std::size_t phase = 0; phase < monster.phasesCnt; ++phase)
                monster.phases[phase].ComputeThreshold(monster.maxHp);
        }
    }

    // 사냥터 몬스터는 세 단계로 만든다.
    // 1. Monsters.csv의 종류별 기본 몬스터를 모든 Zone에 복사한다.
    // 2. HuntingZones.csv의 Zone별 HP·공격력·보상으로 덮어쓴다.
    // 3. HuntingSkillOverrides.csv로 특정 스텝의 스킬을 바꾼다.
    HuntingTable::HuntingTable(const std::filesystem::path& directory, const SkillTable& skills) {
        const auto monsterSkillCount = skills.monster.size();
        const auto baseMonsters = LoadMonsterData(directory, monsterSkillCount);
        LoadZones(directory / "HuntingZones.csv", baseMonsters, monsterSkillCount);
        ApplySkillOverrides(directory / "HuntingSkillOverrides.csv", monsterSkillCount);
        LoadSpecies(directory / "HuntingSpecies.csv");
    }

    void HuntingTable::LoadZones(const std::filesystem::path& path, const std::vector<MonsterData>& baseMonsters, std::size_t monsterSkillCount) {
        CsvReader csv(path, {"zoneID", "label", "minLevel", "maxLevel", "regularHp", "strongHp", "bossHp",
            "regularAttack", "strongAttack", "bossAttack", "regularExp", "strongExp", "bossExp", "regularGold", "strongGold"});
        while (csv.ReadRow()) {
            const auto zoneID = csv.GetUnsigned<uint16_t>("zoneID");
            const auto stats = ReadZoneStats(csv);
            csv.Require(zoneID == zones.size() + 1 && zoneID <= Core::ZONE_COUNT, "zoneID");
            csv.Require(IsValidName(csv.Get("label")), "label");
            csv.Require(zoneID == Core::TOWN_ZONE_ID ? IsValidTownStats(stats) : IsValidHuntingStats(stats));

            auto& zone = zones.emplace_back(ZoneMonsters{.monsters = {baseMonsters[0], baseMonsters[1], baseMonsters[2]}});
            for (std::size_t type = 0; type < MONSTER_ARCHETYPE_COUNT; ++type) {
                zone.speciesIDs[type] = static_cast<uint16_t>(type);
                zone.available[type] = stats.monsters[type].hp != 0;
                if (!zone.available[type])
                    continue;
                ApplyZoneStats(zone.monsters[type], stats.monsters[type]);
                ValidateMonsterData(zone.monsters[type], monsterSkillCount, path);
            }
        }
        csv.Require(zones.size() == Core::ZONE_COUNT, "zoneID");
    }

    void HuntingTable::ApplySkillOverrides(const std::filesystem::path& path, std::size_t monsterSkillCount) {
        CsvReader csv(path, {"zoneID", "monsterType", "phaseIndex", "stepIndex", "skillID", "delayTicks"});
        std::set<std::tuple<uint16_t, uint16_t, uint8_t, uint16_t>> overridden;
        while (csv.ReadRow()) {
            const auto zoneID = csv.GetUnsigned<uint16_t>("zoneID");
            const auto type = csv.GetUnsigned<uint16_t>("monsterType");
            csv.Require(HasMonster(zoneID, type), "monsterType");
            auto& monster = zones[zoneID - 1].monsters[type];
            const auto phase = csv.GetUnsigned<uint8_t>("phaseIndex");
            csv.Require(phase < monster.phasesCnt, "phaseIndex");
            const auto step = csv.GetUnsigned<uint16_t>("stepIndex");
            csv.Require(step < monster.phases[phase].stepCnt, "stepIndex");
            const bool firstOverride = overridden.emplace(zoneID, type, phase, step).second;
            csv.Require(firstOverride, "stepIndex");
            const auto skill = csv.GetUnsigned<uint16_t>("skillID");
            csv.Require(skill < monsterSkillCount, "skillID");
            monster.phases[phase].steps[step] = SkillStep{.skillID = skill, .delayTicks = csv.GetUnsigned<uint32_t>("delayTicks")};
        }
    }

    void HuntingTable::LoadSpecies(const std::filesystem::path& path) {
        CsvReader csv(path, {"speciesID", "zoneID", "monsterType", "name"});
        std::vector<std::array<bool, MONSTER_ARCHETYPE_COUNT>> assigned(zones.size());
        while (csv.ReadRow()) {
            const auto speciesID = csv.GetUnsigned<uint16_t>("speciesID");
            const auto zoneID = csv.GetUnsigned<uint16_t>("zoneID");
            const auto type = csv.GetUnsigned<uint16_t>("monsterType");
            csv.Require(HasMonster(zoneID, type) && !assigned[zoneID - 1][type], "monsterType");
            csv.Require(IsValidName(csv.Get("name")), "name");
            auto& zone = zones[zoneID - 1];
            auto& zoneAssigned = assigned[zoneID - 1];
            for (std::size_t other = 0; other < MONSTER_ARCHETYPE_COUNT; ++other)
                csv.Require(!zoneAssigned[other] || zone.speciesIDs[other] != speciesID, "speciesID");
            zoneAssigned[type] = true;
            zone.speciesIDs[type] = speciesID;
        }
        for (std::size_t index = 0; index < zones.size(); ++index) {
            for (std::size_t type = 0; type < MONSTER_ARCHETYPE_COUNT; ++type)
                csv.Require(!zones[index].available[type] || assigned[index][type], "monsterType");
        }
    }

    bool HuntingTable::HasMonster(uint16_t zoneID, uint16_t monsterType) const {
        return zoneID >= 1 && zoneID <= zones.size() && monsterType < MONSTER_ARCHETYPE_COUNT
            && zones[zoneID - 1].available[monsterType];
    }

    uint16_t HuntingTable::HuntingSpeciesID(uint16_t zoneID, uint16_t monsterType) const {
        if (zoneID == 0 || zoneID > zones.size() || monsterType >= MONSTER_ARCHETYPE_COUNT)
            return monsterType;
        return zones[zoneID - 1].speciesIDs[monsterType];
    }

    const MonsterData& HuntingTable::GetHuntingMonsterData(uint16_t zoneID, uint16_t monsterType) const {
        if (!HasMonster(zoneID, monsterType))
            throw std::out_of_range("Monster type is not available in this hunting zone.");
        return zones[zoneID - 1].monsters[monsterType];
    }
}

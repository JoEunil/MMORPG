module;
#include <cstddef>
#include <cstdint>

module Core.Data.Monster;
import <bit>;
import <stdexcept>;
import <string>;
import <vector>;
import <unordered_map>;
import <filesystem>;

import Core.Data.CsvReader;

namespace Data {
    namespace {
        using PhaseLists = std::unordered_map<uint16_t, std::vector<Phase>>;

        PhaseLists LoadPhases(const std::filesystem::path& path) {
            CsvReader csv(path, {"monsterID", "phaseIndex", "hpThreshold"});
            PhaseLists result;
            while (csv.ReadRow()) {
                auto& phases = result[csv.GetUnsigned<uint16_t>("monsterID")];
                const auto index = csv.GetUnsigned<uint8_t>("phaseIndex");
                const float threshold = csv.GetFloat("hpThreshold");
                csv.Require(index == phases.size() && phases.size() < MAX_PHASES, "phaseIndex");
                csv.Require(threshold > 0 && threshold <= 1 && (phases.empty() || threshold < phases.back().hpThreshold), "hpThreshold");
                phases.push_back(Phase{.hpThreshold = threshold});
            }
            return result;
        }

        void LoadSkillSteps(const std::filesystem::path& path, PhaseLists& phaseLists, std::size_t monsterSkillCount) {
            CsvReader csv(path, {"monsterID", "phaseIndex", "stepIndex", "skillID", "delayTicks"});
            while (csv.ReadRow()) {
                const auto found = phaseLists.find(csv.GetUnsigned<uint16_t>("monsterID"));
                csv.Require(found != phaseLists.end(), "monsterID");
                const auto phaseIndex = csv.GetUnsigned<uint8_t>("phaseIndex");
                csv.Require(phaseIndex < found->second.size(), "phaseIndex");
                auto& phase = found->second[phaseIndex];
                const auto stepIndex = csv.GetUnsigned<uint16_t>("stepIndex");
                const auto skillID = csv.GetUnsigned<uint16_t>("skillID");
                csv.Require(stepIndex == phase.stepCnt && phase.stepCnt < MAX_STEPS_PER_PHASE, "stepIndex");
                csv.Require(skillID < monsterSkillCount, "skillID");
                phase.steps[phase.stepCnt++] = SkillStep{.skillID = skillID, .delayTicks = csv.GetUnsigned<uint32_t>("delayTicks")};
            }
        }

        bool IsValidPhases(const MonsterData& monster, std::size_t monsterSkillCount) {
            for (std::size_t index = 0; index < monster.phasesCnt; ++index) {
                const auto& phase = monster.phases[index];
                if (!std::has_single_bit(phase.stepCnt) || phase.stepCnt > MAX_STEPS_PER_PHASE)
                    return false;
                // 두 번째 phase부터는 살아 있는 동안(HP 1 이상) 들어갈 수 있도록 기준값이 2 이상이어야 한다.
                if (index > 0 && (phase.hpThresholdAbs < 2 || phase.hpThresholdAbs >= monster.phases[index - 1].hpThresholdAbs))
                    return false;
                for (std::size_t step = 0; step < phase.stepCnt; ++step) {
                    if (phase.steps[step].skillID >= monsterSkillCount)
                        return false;
                }
            }
            return true;
        }
    }

    // Monsters.csv의 HP·공격력·보상은 템플릿 값이다. 사냥터마다 HuntingZones.csv의 값으로 덮어쓴다.
    std::vector<MonsterData> LoadMonsterData(const std::filesystem::path& directory, std::size_t monsterSkillCount) {
        if (monsterSkillCount == 0)
            throw std::logic_error("Load skill data before monster data.");
        const auto phasesPath = directory / "MonsterPhases.csv";
        auto phaseLists = LoadPhases(phasesPath);
        LoadSkillSteps(directory / "MonsterSkillSteps.csv", phaseLists, monsterSkillCount);

        CsvReader csv(directory / "Monsters.csv", {"monsterID", "maxHp", "attack", "respawn", "aggroTimeOut", "moveSpeed",
            "chaseDistance", "rewardExp", "rewardGold"});
        std::vector<MonsterData> result;
        while (csv.ReadRow()) {
            const auto id = csv.GetUnsigned<uint16_t>("monsterID");
            const auto found = phaseLists.find(id);
            csv.Require(id == result.size() && id < MONSTER_ARCHETYPE_COUNT && found != phaseLists.end(), "monsterID");
            const MonsterData monster{
                id,
                csv.GetUnsigned<uint32_t>("maxHp"),
                csv.GetUnsigned<uint32_t>("attack"),
                csv.GetUnsigned<uint32_t>("respawn"),
                csv.GetUnsigned<uint32_t>("aggroTimeOut"),
                csv.GetFloat("moveSpeed"),
                csv.GetFloat("chaseDistance"),
                found->second,
                Reward{.exp = csv.GetUnsigned<uint32_t>("rewardExp"), .gold = csv.GetUnsigned<uint64_t>("rewardGold")}
            };
            csv.Require(monster.maxHp > 0 && FitsInt32(monster.maxHp), "maxHp");
            csv.Require(monster.respawn > 0, "respawn");
            csv.Require(monster.moveSpeed > 0, "moveSpeed");
            csv.Require(monster.chaseDistance > 0, "chaseDistance");
            ValidateMonsterData(monster, monsterSkillCount, phasesPath);
            result.push_back(monster);
        }
        csv.Require(result.size() == MONSTER_ARCHETYPE_COUNT, "monsterID");
        for (const auto& [id, phases] : phaseLists) {
            if (id >= result.size())
                throw std::runtime_error(phasesPath.string() + " [monsterID=" + std::to_string(id) + "]: invalid data");
        }
        return result;
    }

    void ValidateMonsterData(const MonsterData& monster, std::size_t monsterSkillCount, const std::filesystem::path& source) {
        if (!IsValidPhases(monster, monsterSkillCount))
            throw std::runtime_error(source.string() + " [monsterID=" + std::to_string(monster.id) + "]: invalid data");
    }
}

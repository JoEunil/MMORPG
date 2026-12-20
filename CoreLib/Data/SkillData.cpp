module;
#include <cstdint>

module Core.Data.Skill;
import <limits>;
import <vector>;
import <filesystem>;

import Core.Data.CsvReader;

namespace Data {
    namespace {
        // 범위 종류마다 쓰는 치수만 양수이고, 쓰지 않는 치수는 0이어야 한다.
        bool IsValidRange(const SkillRange& range, SkillActionType action) {
            const bool circular = range.type == SkillRangeType::Circle || range.type == SkillRangeType::VerticalSectors
                || range.type == SkillRangeType::HorizontalSectors;
            const bool rectangle = range.type == SkillRangeType::Rectangle;
            const bool ring = range.type == SkillRangeType::SquareRing;
            if (range.radius < 0 || range.length < 0 || range.width < 0 || range.outerSideLength < 0 || range.innerSideLength < 0)
                return false;
            if (range.type == SkillRangeType::None && action != SkillActionType::Charging)
                return false;
            return (circular ? range.radius > 0 : range.radius == 0)
                && (rectangle ? range.length > 0 && range.width > 0 : range.length == 0 && range.width == 0)
                && (ring ? range.outerSideLength > 0 && range.innerSideLength < range.outerSideLength
                         : range.outerSideLength == 0 && range.innerSideLength == 0);
        }

        std::vector<SkillData> LoadSkills(const std::filesystem::path& path) {
            CsvReader csv(path, {"skillID", "flags", "mana", "coolDown"});
            std::vector<SkillData> result;
            while (csv.ReadRow()) {
                const SkillData skill{
                    .skillID = csv.GetUnsigned<uint16_t>("skillID"),
                    .flags = csv.GetUnsigned<uint8_t>("flags"),
                    .mana = csv.GetUnsigned<uint32_t>("mana"),
                    .coolDown = csv.GetUnsigned<uint32_t>("coolDown"),
                    .phases = {}
                };
                csv.Require(skill.skillID == result.size(), "skillID");
                csv.Require((skill.flags & ~(SkillFlags::Critical | SkillFlags::AreaOfEffect)) == 0, "flags");
                result.push_back(skill);
            }
            csv.Require(!result.empty(), "skillID");
            return result;
        }

        void LoadSkillPhases(const std::filesystem::path& path, std::vector<SkillData>& skills) {
            CsvReader csv(path, {"skillID", "phaseIndex", "tick", "actionID", "rangeType", "radius", "length", "width", "outerSideLength", "innerSideLength", "attack"});
            while (csv.ReadRow()) {
                const auto id = csv.GetUnsigned<uint16_t>("skillID");
                csv.Require(id < skills.size(), "skillID");
                auto& phases = skills[id].phases;
                const auto phaseIndex = csv.GetUnsigned<uint16_t>("phaseIndex");
                csv.Require(phaseIndex == phases.size() && phases.size() < std::numeric_limits<uint16_t>::max(), "phaseIndex");

                const auto action = csv.GetUnsigned<uint8_t>("actionID");
                const auto rangeType = csv.GetUnsigned<uint8_t>("rangeType");
                csv.Require(action <= static_cast<uint8_t>(SkillActionType::Hit), "actionID");
                csv.Require(rangeType <= static_cast<uint8_t>(SkillRangeType::SquareRing), "rangeType");
                const SkillPhase phase{
                    .tick = csv.GetUnsigned<uint32_t>("tick"),
                    .actionID = static_cast<SkillActionType>(action),
                    .range = SkillRange{
                        .type = static_cast<SkillRangeType>(rangeType),
                        .radius = csv.GetFloat("radius"),
                        .length = csv.GetFloat("length"),
                        .width = csv.GetFloat("width"),
                        .outerSideLength = csv.GetFloat("outerSideLength"),
                        .innerSideLength = csv.GetFloat("innerSideLength")
                    },
                    .attack = csv.GetUnsigned<uint32_t>("attack")
                };
                csv.Require(IsValidRange(phase.range, phase.actionID), "rangeType");
                phases.push_back(phase);
            }
            for (const auto& skill : skills)
                csv.Require(!skill.phases.empty(), "skillID");
        }

        std::vector<SkillData> LoadSkillData(const std::filesystem::path& skillsPath, const std::filesystem::path& phasesPath) {
            auto skills = LoadSkills(skillsPath);
            LoadSkillPhases(phasesPath, skills);
            return skills;
        }
    }

    SkillTable::SkillTable(const std::filesystem::path& directory)
        : player(LoadSkillData(directory / "PlayerSkills.csv", directory / "PlayerSkillPhases.csv"))
        , monster(LoadSkillData(directory / "MonsterSkills.csv", directory / "MonsterSkillPhases.csv")) {}
}

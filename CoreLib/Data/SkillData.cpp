module;
#include <limits>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>
#include <filesystem>

module Core.Data.SkillData;

import Core.Data.CsvReader;

namespace Data {
    namespace {
        std::vector<SkillData> playerSkills;
        std::vector<SkillData> monsterSkills;
        bool skillsInitialized = false;

        std::vector<SkillData> LoadSkillData(const std::filesystem::path& skillsPath, const std::filesystem::path& phasesPath) {
            CsvReader skills(skillsPath, {"skillID", "flags", "mana", "coolDown"});
            std::vector<SkillData> result;
            while (skills.ReadRow()) {
                const auto id = skills.GetUnsigned<uint16_t>("skillID");
                if (id != result.size())
                    skills.Fail("skillID", "skill IDs must be consecutive from zero");
                const auto flags = skills.GetUnsigned<uint8_t>("flags");
                if ((flags & ~(SkillFlags::Critical | SkillFlags::AreaOfEffect)) != 0)
                    skills.Fail("flags", "unknown skill flag bits");
                result.push_back(SkillData{
                    .skillID = id,
                    .flags = flags,
                    .mana = skills.GetUnsigned<uint32_t>("mana"),
                    .coolDown = skills.GetUnsigned<uint32_t>("coolDown"),
                    .phases = {}
                });
            }
            if (result.empty())
                skills.Fail("skillID", "skill catalog cannot be empty");

            CsvReader phases(phasesPath, {"skillID", "phaseIndex", "tick", "actionID", "rangeType", "radius", "length", "width", "outerSideLength", "innerSideLength", "attack"});
            while (phases.ReadRow()) {
                const auto id = phases.GetUnsigned<uint16_t>("skillID");
                if (id >= result.size())
                    phases.Fail("skillID", "phase references an unknown skill ID");
                auto& skill = result[id];
                const auto phaseIndex = phases.GetUnsigned<uint16_t>("phaseIndex");
                if (phaseIndex != skill.phases.size() || skill.phases.size() >= std::numeric_limits<uint16_t>::max())
                    phases.Fail("phaseIndex", "phases must be consecutive from zero and fit the runtime phase counter");
                const auto action = phases.GetUnsigned<uint8_t>("actionID");
                if (action > static_cast<uint8_t>(SkillActionType::Hit))
                    phases.Fail("actionID", "expected 0 (Charging) or 1 (Hit)");
                const auto range = phases.GetUnsigned<uint8_t>("rangeType");
                if (range > static_cast<uint8_t>(SkillRangeType::SquareRing))
                    phases.Fail("rangeType", "unknown skill range type");
                SkillRange shape{
                    .type = static_cast<SkillRangeType>(range),
                    .radius = phases.GetFloat("radius"),
                    .length = phases.GetFloat("length"),
                    .width = phases.GetFloat("width"),
                    .outerSideLength = phases.GetFloat("outerSideLength"),
                    .innerSideLength = phases.GetFloat("innerSideLength")
                };
                for (const auto column : {"radius", "length", "width", "outerSideLength", "innerSideLength"})
                    if (phases.GetFloat(column) < 0)
                        phases.Fail(column, "range dimensions must be nonnegative");

                switch (shape.type) {
                case SkillRangeType::None:
                    if (action != static_cast<uint8_t>(SkillActionType::Charging))
                        phases.Fail("actionID", "empty ranges cannot hit");
                    break;
                case SkillRangeType::Circle:
                case SkillRangeType::VerticalSectors:
                case SkillRangeType::HorizontalSectors:
                    if (shape.radius == 0)
                        phases.Fail("radius", "circular ranges require a positive radius");
                    break;
                case SkillRangeType::Rectangle:
                    if (shape.length == 0) phases.Fail("length", "rectangles require a positive length");
                    if (shape.width == 0) phases.Fail("width", "rectangles require a positive width");
                    break;
                case SkillRangeType::SquareRing:
                    if (shape.outerSideLength == 0)
                        phases.Fail("outerSideLength", "square rings require a positive outer side length");
                    if (shape.innerSideLength >= shape.outerSideLength)
                        phases.Fail("innerSideLength", "inner side length must be smaller than outer side length");
                    break;
                }
                const bool circular = shape.type == SkillRangeType::Circle || shape.type == SkillRangeType::VerticalSectors
                    || shape.type == SkillRangeType::HorizontalSectors;
                if (!circular && shape.radius != 0) phases.Fail("radius", "unused dimensions must be zero");
                if (shape.type != SkillRangeType::Rectangle) {
                    if (shape.length != 0) phases.Fail("length", "unused dimensions must be zero");
                    if (shape.width != 0) phases.Fail("width", "unused dimensions must be zero");
                }
                if (shape.type != SkillRangeType::SquareRing) {
                    if (shape.outerSideLength != 0) phases.Fail("outerSideLength", "unused dimensions must be zero");
                    if (shape.innerSideLength != 0) phases.Fail("innerSideLength", "unused dimensions must be zero");
                }
                skill.phases.push_back(SkillPhase{
                    .tick = phases.GetUnsigned<uint32_t>("tick"),
                    .actionID = static_cast<SkillActionType>(action),
                    .range = shape,
                    .attack = phases.GetUnsigned<uint32_t>("attack")
                });
            }
            for (const auto& skill : result)
                if (skill.phases.empty())
                    phases.Fail("skillID", "missing phases for skill " + std::to_string(skill.skillID));
            return result;
        }
    }

    const std::vector<SkillData>& skillList = playerSkills;
    const std::vector<SkillData>& monsterSkillList = monsterSkills;

    void InitializeSkillData(const std::filesystem::path& directory) {
        if (skillsInitialized)
            throw std::logic_error("Skill data is already initialized.");
        auto players = LoadSkillData(directory / "PlayerSkills.csv", directory / "PlayerSkillPhases.csv");
        auto monsters = LoadSkillData(directory / "MonsterSkills.csv", directory / "MonsterSkillPhases.csv");
        playerSkills.swap(players);
        monsterSkills.swap(monsters);
        skillsInitialized = true;
    }
}

#pragma once
#include <limits>
#include <cstdint>
#include <filesystem>
#include <algorithm>
#include <vector>

namespace Data {
    inline constexpr uint32_t parryWindowTicks = 5;
    inline constexpr uint32_t parryCooldownTicks = 60;
    inline constexpr uint32_t parryCharges = 1;
    inline constexpr uint8_t parrySkillSlot = 254;
    inline constexpr uint32_t parrySkillID = (std::numeric_limits<uint32_t>::max)();
    enum class SkillRangeType : uint8_t {
        None = 0,
        Circle = 1,     // 원형
        Rectangle = 2,  // 직사각형 (전방)
        VerticalSectors = 3,   // 위·아래 고정 부채꼴
        HorizontalSectors = 4, // 좌·우 고정 부채꼴
        SquareRing = 5,        // 중심 기준 사각 테두리
    };
    enum class SkillActionType : uint8_t {
        Charging = 0,
        Hit = 1,
    };

    namespace SkillFlags {
        inline constexpr uint8_t None = 0;
        inline constexpr uint8_t Critical = 1 << 0;
        inline constexpr uint8_t AreaOfEffect = 1 << 1;
    }

    struct SkillRange {
        SkillRangeType type;
        float radius = 0;
        float length = 0;
        float width = 0;
        float outerSideLength = 0;
        float innerSideLength = 0;
        bool InRange(uint8_t dir, float cx, float cy, float mx, float my) const;
        bool InRangeAngle(float aimAngle, float cx, float cy, float mx, float my) const;
    };

    struct SkillPhase {
        uint32_t tick; // 해당 phase 처리까지 wait tick, 처리후 다음 phase 전환
        SkillActionType actionID;
        SkillRange range;
        uint32_t attack;
    };

    struct SkillData {
        uint16_t skillID;
        uint8_t flags; // SkillFlags bitmask
        uint32_t mana;
        uint32_t coolDown;
        std::vector<SkillPhase> phases;
    };

    extern const std::vector<SkillData>& skillList;
    extern const std::vector<SkillData>& monsterSkillList;

    std::vector<SkillData> LoadSkillData(const std::filesystem::path& skillsPath, const std::filesystem::path& phasesPath);
    void InitializeSkillData(const std::filesystem::path& directory);
}

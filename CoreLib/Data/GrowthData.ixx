module;
#include <cstdint>
#include <filesystem>
#include <vector>

export module Core.Data.GrowthData;

export namespace Data {
    struct GrowthLevelData {
        uint16_t level;
        uint32_t requiredTotalExp;
        uint32_t maxHpIncrease;
    };

    inline constexpr uint16_t growthMaxLevel = 100;
    extern const std::vector<GrowthLevelData>& growthLevels;

    void InitializeGrowthData(const std::filesystem::path& path);
}

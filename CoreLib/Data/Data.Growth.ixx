module;
#include <cstdint>

export module Core.Data.Growth;
import <filesystem>;
import <vector>;

export namespace Data {
    struct GrowthLevelData {
        uint16_t level;
        uint32_t requiredTotalExp;
        uint32_t maxHpIncrease;
    };

    inline constexpr uint16_t growthMaxLevel = 100;
    using GrowthTable = std::vector<GrowthLevelData>;

    GrowthTable LoadGrowthTable(const std::filesystem::path& path);
}

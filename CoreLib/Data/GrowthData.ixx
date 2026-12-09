module;
#include <cstdint>

export module Core.Data.GrowthData;
import <filesystem>;
import <vector>;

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

module;
#include <cstdint>

module Core.Data.Growth;
import <vector>;
import <filesystem>;

import Core.Data.CsvReader;

namespace Data {
    namespace {
        std::vector<GrowthLevelData> LoadGrowthData(const std::filesystem::path& path) {
            CsvReader csv(path, {"level", "requiredTotalExp", "maxHpIncrease"});
            std::vector<GrowthLevelData> result;
            result.reserve(growthMaxLevel);
            while (csv.ReadRow()) {
                const GrowthLevelData row{
                    .level = csv.GetUnsigned<uint16_t>("level"),
                    .requiredTotalExp = csv.GetUnsigned<uint32_t>("requiredTotalExp"),
                    .maxHpIncrease = csv.GetUnsigned<uint32_t>("maxHpIncrease")
                };
                const bool firstLevel = result.empty();
                csv.Require(row.level == result.size() + 1 && row.level <= growthMaxLevel, "level");
                csv.Require(firstLevel ? row.requiredTotalExp == 0 : row.requiredTotalExp > result.back().requiredTotalExp, "requiredTotalExp");
                csv.Require(FitsInt32(row.maxHpIncrease) && (!firstLevel || row.maxHpIncrease == 0), "maxHpIncrease");
                result.push_back(row);
            }
            csv.Require(result.size() == growthMaxLevel, "level");
            return result;
        }
    }

    GrowthTable LoadGrowthTable(const std::filesystem::path& path) {
        return LoadGrowthData(path);
    }
}

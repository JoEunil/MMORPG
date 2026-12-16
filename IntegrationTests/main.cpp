#include <gtest/gtest.h>
import <iostream>;
import <filesystem>;
import <optional>;

import Core.Data;

namespace TestSupport {
    namespace {
        const Data::GameData* gameData = nullptr;
    }

    const Data::GameData& GetGameData() { return *gameData; }
}

int main(int argc, char** argv) {
    std::optional<Data::GameData> data;
    try {
        const auto dataDirectory = std::filesystem::absolute(argv[0]).parent_path() / "Data";
        data.emplace(dataDirectory);
    }
    catch (const std::exception& error) {
        std::cerr << "Game data load failed: " << error.what() << '\n';
        return 1;
    }
    TestSupport::gameData = &*data;
    ::testing::InitGoogleTest(&argc, argv);
    const int result = RUN_ALL_TESTS();
    TestSupport::gameData = nullptr;
    return result;
}

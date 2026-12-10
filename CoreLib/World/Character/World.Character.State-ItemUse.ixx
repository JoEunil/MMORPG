module;
#include <cstdint>
#include <cstddef>

export module Core.World.Character.State:ItemUse;
import <array>;

import Core.Data.Item;
import Core.Packet.Types;

namespace Core {
    struct ItemUseState {
        ItemUseResponseBody lastResponse = {};
        std::array<uint32_t, static_cast<std::size_t>(Data::PotionType::Count)> cooldownTicks{};

        void AdvanceTick() noexcept {
            for (auto& remaining : cooldownTicks)
                if (remaining != 0)
                    --remaining;
        }
    };
}

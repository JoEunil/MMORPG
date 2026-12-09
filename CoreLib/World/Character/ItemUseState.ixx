module;
#include <array>
#include <cstdint>
#include <cstddef>

export module Core.World.Character.ItemUseState;

export import Core.Data.PotionType;
export import Core.Packet.PacketTypes;

export namespace Core {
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

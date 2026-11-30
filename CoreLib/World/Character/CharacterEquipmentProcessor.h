#pragma once

#include <cstdint>
#include <optional>
#include "../../Packet/PacketTypes.h"

namespace Core {
    class IInventoryOperations;
    class ZoneCharacterStorage;

    class CharacterEquipmentProcessor {
        ZoneCharacterStorage& characters;
        inline static IInventoryOperations* inventory = nullptr;

    public:
        explicit CharacterEquipmentProcessor(ZoneCharacterStorage& storage) : characters(storage) {}
        static void Initialize(IInventoryOperations* items) { inventory = items; }
        std::optional<EquipmentResponseBody> Process(uint64_t sessionID, uint64_t requestID, uint64_t ownershipEpoch,
            bool write, uint8_t slot, uint32_t itemID);
    };
}

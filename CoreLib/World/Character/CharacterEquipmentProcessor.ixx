module;
#include <cstdint>
#include <optional>

export module Core.World.Character.CharacterEquipmentProcessor;

export import Core.Packet.PacketTypes;
import Core.Interface.IInventoryOperations;
import Core.World.Storage.ZoneCharacterStorage;

export namespace Core {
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

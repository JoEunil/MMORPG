module;
#include <cstdint>

export module Core.World.Character.Equipment.Processor;
import <optional>;

import Core.Data.Item;
import Core.Packet.Types;
import Core.Interface.IInventoryOperations;
import Core.World.Storage.Character;

export namespace Core {
    class CharacterEquipmentProcessor {
    public:
        CharacterEquipmentProcessor(ZoneCharacterStorage& storage, IInventoryOperations* inventory, const Data::ItemTable& items)
            : characters(storage), inventory(inventory), items(items) {}
        std::optional<EquipmentResponseBody> Process(uint64_t sessionID, uint64_t requestID, uint64_t ownershipEpoch,
            bool write, uint8_t slot, uint32_t itemID);

    private:
        ZoneCharacterStorage& characters;
        IInventoryOperations* const inventory;
        const Data::ItemTable& items;
    };
}

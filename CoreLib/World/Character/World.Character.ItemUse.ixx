module;

export module Core.World.Character.ItemUse;
import <optional>;

import Core.Packet.Types;
import Core.Data.Item;
import Core.World.Character.State;
import Core.Interface.IInventoryOperations;
import Core.World.Storage.Character;

export namespace Core {
    struct ItemUseOutcome {
        ItemUseResponseBody response;
        bool changed = false;
    };

    class ItemUseProcessor {
    public:
        ItemUseProcessor(ZoneCharacterStorage& storage, IInventoryOperations* inventory, const Data::ItemTable& items)
            : characters(storage), inventory(inventory), items(items) {}
        std::optional<ItemUseResponseBody> Process(uint64_t sessionID, const ItemUseRequestBody& request);

    private:
        ZoneCharacterStorage& characters;
        IInventoryOperations* const inventory;
        const Data::ItemTable& items;

        ItemUseOutcome Apply(CharacterState& character, const ItemUseRequestBody& request);
        ItemUseOutcome ApplyHPPotion(CharacterState& character, const ItemUseRequestBody& request, const Data::ItemDataPotion& potion);
        ItemUseOutcome ApplyMPPotion(CharacterState& character, const ItemUseRequestBody& request, const Data::ItemDataPotion& potion);
        ItemUseOutcome ConsumePotion(CharacterState& character, const ItemUseRequestBody& request, const Data::ItemDataPotion& potion, bool resourceFull);
    };
}

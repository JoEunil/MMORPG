module;
#include <optional>

export module Core.World.Character.ItemUseProcessor;

export import Core.Packet.PacketTypes;
import Core.Data.ItemData;
import Core.World.Character.CharacterState;
import Core.Interface.IInventoryOperations;
import Core.World.Storage.ZoneCharacterStorage;

export namespace Core {
    struct ItemUseOutcome {
        ItemUseResponseBody response;
        bool changed = false;
    };

    class ItemUseProcessor {
        ZoneCharacterStorage& characters;
        inline static IInventoryOperations* inventory = nullptr;

        static ItemUseOutcome Apply(CharacterState& character, const ItemUseRequestBody& request);
        static ItemUseOutcome ApplyHPPotion(CharacterState& character, const ItemUseRequestBody& request, const Data::ItemDataPotion& potion);
        static ItemUseOutcome ApplyMPPotion(CharacterState& character, const ItemUseRequestBody& request, const Data::ItemDataPotion& potion);
        static ItemUseOutcome ConsumePotion(CharacterState& character, const ItemUseRequestBody& request, const Data::ItemDataPotion& potion, bool resourceFull);

    public:
        explicit ItemUseProcessor(ZoneCharacterStorage& storage) : characters(storage) {}
        static void Initialize(IInventoryOperations* items) { inventory = items; }
        std::optional<ItemUseResponseBody> Process(uint64_t sessionID, const ItemUseRequestBody& request);
    };
}

module;
#include <cstdint>

export module Core.Data.Item;
import <filesystem>;
import <functional>;
import <optional>;
import <string>;
import <unordered_map>;
import <variant>;
import Core.Interface.IItemData;

export namespace Data {
    enum class PotionType : uint8_t {
        HP = 0,
        MP = 1,
        Count = 2
    };

    struct ItemDataPotion {
        PotionType type = PotionType::HP;
        uint32_t recovery = 0;
        uint32_t cooldownTicks = 0;
    };

    struct ItemDataWeapon {
        uint16_t attackBonus = 0;
    };

    struct ItemDataShield {
        uint8_t defensePercent = 0;
    };

    struct ItemDataArmor {
        uint8_t defensePercent = 0;
    };

    struct ItemData {
        std::string name;
        uint32_t weight;
        std::variant<ItemDataPotion, ItemDataWeapon, ItemDataShield, ItemDataArmor> details;

        ItemType GetType() const;

        std::optional<EquipmentSlot> GetEquipmentSlot() const;
    };


    class ItemTable : public Core::IItemData {
    public:
        explicit ItemTable(const std::filesystem::path& directory);
        std::optional<std::reference_wrapper<const ItemData>> FindItem(uint32_t itemID) const;
        std::optional<ItemType> FindItemType(uint32_t itemID) const override;
        bool CanEquip(EquipmentSlot slot, uint32_t itemID) const override;

    private:
        const std::unordered_map<uint32_t, ItemData> items;
    };
}

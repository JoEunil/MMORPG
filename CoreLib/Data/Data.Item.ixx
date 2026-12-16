module;
#include <cstdint>

export module Core.Data.Item;
import <filesystem>;
import <functional>;
import <optional>;
import <string>;
import <unordered_map>;
import <variant>;

export namespace Data {
    enum class PotionType : uint8_t {
        HP = 0,
        MP = 1,
        Count = 2
    };

    // Existing marketplace categories; weapon and shield share category 2.
    enum class ItemType : uint16_t {
        Potion = 1,
        WeaponShield = 2,
        Armor = 3
    };

    enum class EquipmentSlot : uint8_t {
        Weapon = 0,
        Shield = 1,
        Body = 2
    };

    inline constexpr bool IsValidEquipmentSlot(EquipmentSlot slot) {
        return slot == EquipmentSlot::Weapon || slot == EquipmentSlot::Shield || slot == EquipmentSlot::Body;
    }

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


    class ItemTable {
        const std::unordered_map<uint32_t, ItemData> items;

    public:
        explicit ItemTable(const std::filesystem::path& directory);
        std::optional<std::reference_wrapper<const ItemData>> FindItem(uint32_t itemID) const;
        bool CanEquip(EquipmentSlot slot, uint32_t itemID) const;
    };
}

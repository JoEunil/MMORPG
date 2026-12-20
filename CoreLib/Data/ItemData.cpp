module;
#include <cstdint>

module Core.Data.Item;
import <algorithm>;
import <stdexcept>;
import <variant>;
import <optional>;
import <functional>;
import <string>;
import <string_view>;
import <unordered_map>;
import <filesystem>;

import Core.Data.CsvReader;
import Core.Interface.IItemData;

namespace Data {
    ItemType ItemData::GetType() const {
        if (std::holds_alternative<ItemDataPotion>(details))
            return ItemType::Potion;
        if (std::holds_alternative<ItemDataArmor>(details))
            return ItemType::Armor;
        return ItemType::WeaponShield;
    }

    std::optional<EquipmentSlot> ItemData::GetEquipmentSlot() const {
        if (std::holds_alternative<ItemDataWeapon>(details))
            return EquipmentSlot::Weapon;
        if (std::holds_alternative<ItemDataShield>(details))
            return EquipmentSlot::Shield;
        if (std::holds_alternative<ItemDataArmor>(details))
            return EquipmentSlot::Body;
        return std::nullopt;
    }

    namespace {
        constexpr uint8_t MAX_DEFENSE_PERCENT = 99;

        template<typename ReadDetails>
        void ReadItems(std::unordered_map<uint32_t, ItemData>& result, const std::filesystem::path& path,
            std::initializer_list<std::string_view> columns, ReadDetails readDetails) {
            CsvReader csv(path, columns);
            while (csv.ReadRow()) {
                const auto id = csv.GetUnsigned<uint32_t>("itemID");
                csv.Require(id != 0 && !result.contains(id), "itemID");
                ItemData item{.name = std::string(csv.Get("name")), .weight = csv.GetUnsigned<uint32_t>("weight"), .details = readDetails(csv)};
                csv.Require(IsValidName(item.name), "name");
                csv.Require(item.weight > 0, "weight");
                result.emplace(id, std::move(item));
            }
        }

        ItemDataPotion ReadPotion(const CsvReader& csv) {
            const ItemDataPotion potion{
                .type = static_cast<PotionType>(csv.GetUnsigned<uint8_t>("potionType")),
                .recovery = csv.GetUnsigned<uint32_t>("recovery"),
                .cooldownTicks = csv.GetUnsigned<uint32_t>("cooldownTicks")
            };
            csv.Require(potion.type < PotionType::Count, "potionType");
            csv.Require(potion.recovery > 0 && FitsInt32(potion.recovery), "recovery");
            csv.Require(potion.cooldownTicks > 0, "cooldownTicks");
            return potion;
        }

        uint8_t ReadDefensePercent(const CsvReader& csv) {
            const auto defense = csv.GetUnsigned<uint8_t>("defensePercent");
            csv.Require(defense <= MAX_DEFENSE_PERCENT, "defensePercent");
            return defense;
        }

        std::unordered_map<uint32_t, ItemData> LoadItemData(const std::filesystem::path& directory) {
            std::unordered_map<uint32_t, ItemData> result;
            ReadItems(result, directory / "Potions.csv", {"itemID", "name", "weight", "potionType", "recovery", "cooldownTicks"}, ReadPotion);
            ReadItems(result, directory / "Weapons.csv", {"itemID", "name", "weight", "attackBonus"},
                [](const CsvReader& csv) { return ItemDataWeapon{.attackBonus = csv.GetUnsigned<uint16_t>("attackBonus")}; });
            ReadItems(result, directory / "Shields.csv", {"itemID", "name", "weight", "defensePercent"},
                [](const CsvReader& csv) { return ItemDataShield{.defensePercent = ReadDefensePercent(csv)}; });
            ReadItems(result, directory / "Armors.csv", {"itemID", "name", "weight", "defensePercent"},
                [](const CsvReader& csv) { return ItemDataArmor{.defensePercent = ReadDefensePercent(csv)}; });

            uint8_t maxShieldDefense = 0;
            uint8_t maxBodyDefense = 0;
            for (const auto& [id, item] : result) {
                if (const auto* shield = std::get_if<ItemDataShield>(&item.details))
                    maxShieldDefense = std::max(maxShieldDefense, shield->defensePercent);
                if (const auto* armor = std::get_if<ItemDataArmor>(&item.details))
                    maxBodyDefense = std::max(maxBodyDefense, armor->defensePercent);
            }
            if (result.empty() || maxShieldDefense + maxBodyDefense > MAX_DEFENSE_PERCENT)
                throw std::runtime_error(directory.string() + ": invalid data");
            return result;
        }
    }

    ItemTable::ItemTable(const std::filesystem::path& directory) : items(LoadItemData(directory)) {}

    std::optional<std::reference_wrapper<const ItemData>> ItemTable::FindItem(uint32_t itemID) const {
        const auto found = items.find(itemID);
        if (found == items.end())
            return std::nullopt;
        return std::cref(found->second);
    }

    std::optional<ItemType> ItemTable::FindItemType(uint32_t itemID) const {
        const auto item = FindItem(itemID);
        if (!item)
            return std::nullopt;
        return item->get().GetType();
    }

    bool ItemTable::CanEquip(EquipmentSlot slot, uint32_t itemID) const {
        if (!IsValidEquipmentSlot(slot))
            return false;
        if (itemID == 0)
            return true; // 0은 슬롯을 비운다.
        const auto item = FindItem(itemID);
        return item && item->get().GetEquipmentSlot() == slot;
    }
}

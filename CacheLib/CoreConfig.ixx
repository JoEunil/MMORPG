module;

#include <cstdint>

export module Cache.CoreConfig;
import <optional>;
import Core.Data.Item;

export namespace Cache {
    // Cache가 사용하는 Core의 아이템 조회·장비 규칙을 연결한다.
    inline constexpr uint8_t WEAPON_SLOT = static_cast<uint8_t>(Data::EquipmentSlot::Weapon);
    inline constexpr uint8_t SHIELD_SLOT = static_cast<uint8_t>(Data::EquipmentSlot::Shield);
    inline constexpr uint8_t BODY_SLOT = static_cast<uint8_t>(Data::EquipmentSlot::Body);

    inline std::optional<uint16_t> FindItemType(const Data::ItemTable& items, uint32_t itemID) {
        const auto item = items.FindItem(itemID);
        if (!item)
            return std::nullopt;
        return static_cast<uint16_t>(item->get().GetType());
    }

    inline bool CanEquipItem(const Data::ItemTable& items, uint8_t slot, uint32_t itemID) {
        return items.CanEquip(static_cast<Data::EquipmentSlot>(slot), itemID);
    }
}

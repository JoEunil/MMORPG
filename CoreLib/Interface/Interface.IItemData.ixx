module;
#include <cstdint>

export module Core.Interface.IItemData;
import <optional>;

export namespace Data {
    // 거래소에서 무기와 방패는 같은 분류를 사용한다.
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
}

export namespace Core {
    // 정책: 아이템 분류와 장착 가능 여부의 조회만 제공한다.
    class IItemData {
    public:
        virtual ~IItemData() = default;
        virtual std::optional<Data::ItemType> FindItemType(uint32_t itemID) const = 0;
        // 유효하지 않은 슬롯은 거부하고, itemID 0은 유효한 슬롯의 장비 해제로 처리한다.
        virtual bool CanEquip(Data::EquipmentSlot slot, uint32_t itemID) const = 0;
    };
}

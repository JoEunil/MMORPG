module;
#include <cstdint>

module Core.World.Character.Equipment;
import <limits>;
import <variant>;

import Core.Data.Item;

namespace Core {
    uint16_t Equipment::AttackBonus(const Data::ItemTable& items) const {
        const auto item = items.FindItem(m_weaponID);
        const auto* weapon = !item ? nullptr : std::get_if<Data::ItemDataWeapon>(&item->get().details);
        return weapon == nullptr ? 0 : weapon->attackBonus;
    }

    uint16_t Equipment::EffectiveAttack(uint16_t baseAttack, const Data::ItemTable& items) const {
        const uint32_t total = static_cast<uint32_t>(baseAttack) + AttackBonus(items);
        return static_cast<uint16_t>(total > std::numeric_limits<uint16_t>::max() ? std::numeric_limits<uint16_t>::max() : total);
    }

    uint8_t Equipment::DefensePercent(const Data::ItemTable& items) const {
        uint16_t total = 0;
        if (const auto item = items.FindItem(m_shieldID)) {
            if (const auto* shield = std::get_if<Data::ItemDataShield>(&item->get().details))
                total += shield->defensePercent;
        }
        if (const auto item = items.FindItem(m_bodyID)) {
            if (const auto* armor = std::get_if<Data::ItemDataArmor>(&item->get().details))
                total += armor->defensePercent;
        }
        return static_cast<uint8_t>(total);
    }

    uint64_t Equipment::DamageAfterDefense(uint64_t damage, const Data::ItemTable& items) const {
        if (damage == 0)
            return 0;
        const uint64_t remainingPercent = 100 - DefensePercent(items);
        // Split before multiplication so even a wide incoming hit cannot overflow.
        const uint64_t reduced = damage / 100 * remainingPercent + damage % 100 * remainingPercent / 100;
        return reduced == 0 ? 1 : reduced;
    }
}

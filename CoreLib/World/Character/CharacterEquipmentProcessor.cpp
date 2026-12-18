module;

#include <cstdint>

module Core.World.Character.Equipment.Processor;
import <optional>;

import Core.World.Storage.Character;
import Core.Interface.IInventoryOperations;
import Core.Data.Item;
import Core.Interface.IItemData;
import Core.World.Character.Equipment;

namespace Core {
    std::optional<EquipmentResponseBody> CharacterEquipmentProcessor::Process(uint64_t sessionID, uint64_t requestID, uint64_t ownershipEpoch, bool write, uint8_t slot, uint32_t itemID) {
        EquipmentResponseBody result{
            .requestID = requestID,
            .ownershipEpoch = ownershipEpoch,
            .operation = static_cast<uint8_t>(write ? 1 : 0),
            .status = static_cast<uint8_t>(EquipmentStatus::Invalid),
            .slot = slot,
            .weaponID = 0,
            .shieldID = 0,
            .bodyID = 0,
            .baseAttack = 0,
            .bonusAttack = 0,
            .effectiveAttack = 0,
            .defensePercent = 0
        };
        auto* member = characters.Find(sessionID);
        if (!member)
            return std::nullopt;
        auto& character = *member;
        if (!Data::IsValidEquipmentSlot(static_cast<Data::EquipmentSlot>(slot)) || (!write && slot != 0) ||
            (write && !items.CanEquip(static_cast<Data::EquipmentSlot>(slot), itemID)))
            result.status = static_cast<uint8_t>(EquipmentStatus::Unsupported);
        else if (write && character.hp <= 0)
            result.status = static_cast<uint8_t>(EquipmentStatus::Dead);
        else if (inventory == nullptr)
            result.status = static_cast<uint8_t>(EquipmentStatus::StorageFailure);
        else {
            const auto state = write ? inventory->EquipItem(character.characterID, slot, itemID) : inventory->GetEquipmentState(character.characterID);
            switch (state.status) {
            case EquipmentOperationStatus::Success:
                if (!items.CanEquip(Data::EquipmentSlot::Weapon, state.weaponID) || !items.CanEquip(Data::EquipmentSlot::Shield, state.shieldID) ||
                    !items.CanEquip(Data::EquipmentSlot::Body, state.bodyID) ||
                    (write && (slot == 0      ? state.weaponID
                                  : slot == 1 ? state.shieldID
                                              : state.bodyID) != itemID)) {
                    result.status = static_cast<uint8_t>(EquipmentStatus::StorageFailure);
                    break;
                }
                character.equipment = Core::Equipment(state.weaponID, state.shieldID, state.bodyID);
                result.status = static_cast<uint8_t>(EquipmentStatus::Success);
                break;
            case EquipmentOperationStatus::Missing:
                result.status = static_cast<uint8_t>(EquipmentStatus::Missing);
                break;
            case EquipmentOperationStatus::Busy:
                result.status = static_cast<uint8_t>(EquipmentStatus::Busy);
                break;
            case EquipmentOperationStatus::Unsupported:
                result.status = static_cast<uint8_t>(EquipmentStatus::Unsupported);
                break;
            default:
                result.status = static_cast<uint8_t>(EquipmentStatus::StorageFailure);
                break;
            }
        }
        if (result.status == static_cast<uint8_t>(EquipmentStatus::Success)) {
            result.weaponID = character.equipment.WeaponID();
            result.shieldID = character.equipment.ShieldID();
            result.bodyID = character.equipment.BodyID();
            result.defensePercent = character.equipment.DefensePercent(items);
            result.baseAttack = character.attack;
            result.bonusAttack = character.equipment.AttackBonus(items);
            result.effectiveAttack = character.EffectiveAttack(items);
        }
        return result;
    }
}

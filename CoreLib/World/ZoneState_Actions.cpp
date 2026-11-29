#include "pch.h"
#include <cmath>
#include <limits>
#include "ZoneState.h"
#include "ZoneMovementProcessor.h"
#include "../Interface/IPacket.h"
#include "../Interface/ILogger.h"
#include "../Packet/PacketTypes.h"
#include "../Packet/PacketWriter.h"
#include "WorldMap.h"
#include "ItemUseProcessor.h"
#include "Interface/IZoneTransfer.h"
#include "../Interface/IInventoryOperations.h"
#include "../Data/ItemData.h"

namespace Core {
    void ZoneState::ApplyAction(uint64_t sessionID, const ActionRequestBody& action, IZoneTransfer& zoneTransfer) {
        auto* member = FindCharacter(sessionID);
        if (!member)
            return;
        const auto& character = *member;
        const float previousX = character.x;
        const float previousY = character.y;
        const float previousBudget = character.moveBudget;
        const uint8_t previousDir = character.dir;
        const uint32_t previousDirty = character.dirtyBit;

        Move(sessionID, action.dir, action.x, action.y);
        const auto destination =
            action.ownershipEpoch == (std::numeric_limits<uint64_t>::max)() ? 0 : zoneTransfer.FindDestination(m_zoneID, character.x, character.y);
        if (destination != 0) {
            const float x = character.x, y = character.y, moveBudget = character.moveBudget;
            const uint8_t dir = character.dir;
            RestoreMovement(sessionID, previousX, previousY, previousDir, previousBudget, previousDirty);

            auto transfer = std::make_shared<ZoneTransfer>();
            transfer->character = character;
            transfer->sourceZoneID = m_zoneID;
            transfer->ownershipEpoch = action.ownershipEpoch;
            transfer->x = x;
            transfer->y = y;
            transfer->moveBudget = moveBudget;
            transfer->dir = dir;
            transfer->skillSlot = action.skillSlot;
            transfer->aimAngle = action.aimAngle;
            TryStartZoneTransfer(destination, transfer, zoneTransfer);
            return;
        }

        Skill(sessionID, action.skillSlot, action.aimAngle);
        DirtyCheck(sessionID);
    }

    void ZoneState::ReplenishMoveBudget() { ZoneMovementProcessor(*this).ReplenishMoveBudget(); }
    void ZoneState::Move(uint64_t sessionID, uint8_t dir, float x, float y) {
        ZoneMovementProcessor(*this).Move(sessionID, dir, x, y);
    }

    ParryResponseBody ZoneState::Parry(uint64_t sessionID, const ParryRequestBody& request) {
        ParryResponseBody result{request.requestID, request.ownershipEpoch, static_cast<uint8_t>(ParryStatus::Unavailable), 0, 0};
        auto* member = FindCharacter(sessionID);
        if (!member)
            return result;

        auto& character = *member;
        auto& previous = character.lastParry;
        if (request.requestID < previous.requestID || (request.requestID == previous.requestID && request.ownershipEpoch != previous.ownershipEpoch)) {
            result.status = static_cast<uint8_t>(ParryStatus::StaleRequest);
            return result;
        }
        if (request.requestID == previous.requestID) {
            result.status = previous.status;
        } else {
            if (character.hp <= 0)
                result.status = static_cast<uint8_t>(ParryStatus::Dead);
            else if (character.parryCooldownTicks != 0)
                result.status = static_cast<uint8_t>(ParryStatus::Cooldown);
            else {
                character.parryWindowTicks = Data::parryWindowTicks;
                character.parryCooldownTicks = Data::parryCooldownTicks;
                result.status = static_cast<uint8_t>(ParryStatus::Accepted);
                m_cells[character.cellY][character.cellX].actionResults.push_back(
                    {0, character.zoneInternalID, 0, Data::parrySkillSlot, character.dir, character.x, character.y, Data::parrySkillID, 0,
                        character.dir == 0   ? 0.0f
                        : character.dir == 1 ? 180.0f
                        : character.dir == 2 ? 270.0f
                                             : 90.0f});
            }
            previous = {result.requestID, result.ownershipEpoch, result.status};
        }
        if (result.status == static_cast<uint8_t>(ParryStatus::Accepted) || result.status == static_cast<uint8_t>(ParryStatus::Cooldown)) {
            result.windowRemainingTicks = character.parryWindowTicks;
            result.cooldownRemainingTicks = character.parryCooldownTicks;
        }
        return result;
    }

    void ZoneState::DirtyCheck(uint64_t sessionID) {
        auto* found = FindCharacter(sessionID);
        if (!found) {
            return;
        }
        auto& character = *found;
        m_cells[character.cellY][character.cellX].dirtyChar.push_back(character.zoneInternalID);
    }

    std::optional<ItemUseResponseBody> ZoneState::UseItem(uint64_t sessionID, const ItemUseRequestBody& request) {
        auto* character = FindCharacter(sessionID);
        if (!character)
            return std::nullopt;
        const auto outcome = ItemUseProcessor::Apply(*character, request, inventory);
        if (outcome.changed)
            m_cells[character->cellY][character->cellX].dirtyChar.push_back(character->zoneInternalID);
        return outcome.response;
    }

    std::optional<EquipmentResponseBody> ZoneState::Equipment(uint64_t sessionID, uint64_t requestID, uint64_t ownershipEpoch, bool write, uint8_t slot, uint32_t itemID) {
        EquipmentResponseBody result{requestID, ownershipEpoch, static_cast<uint8_t>(write ? 1 : 0), static_cast<uint8_t>(EquipmentStatus::Invalid), slot, 0, 0,
            0, 0, 0, 0, 0};
        auto* member = FindCharacter(sessionID);
        if (!member)
            return std::nullopt;
        auto& character = *member;
        if (!Data::IsValidEquipmentSlot(static_cast<Data::EquipmentSlot>(slot)) || (!write && slot != 0) ||
            (write && !Data::CanEquip(static_cast<Data::EquipmentSlot>(slot), itemID)))
            result.status = static_cast<uint8_t>(EquipmentStatus::Unsupported);
        else if (write && character.hp <= 0)
            result.status = static_cast<uint8_t>(EquipmentStatus::Dead);
        else if (inventory == nullptr)
            result.status = static_cast<uint8_t>(EquipmentStatus::StorageFailure);
        else {
            const auto state = write ? inventory->EquipItem(character.characterID, slot, itemID) : inventory->GetEquipmentState(character.characterID);
            switch (state.status) {
            case EquipmentOperationStatus::Success:
                if (!Data::CanEquip(Data::EquipmentSlot::Weapon, state.weaponID) || !Data::CanEquip(Data::EquipmentSlot::Shield, state.shieldID) ||
                    !Data::CanEquip(Data::EquipmentSlot::Body, state.bodyID) ||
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
            result.defensePercent = character.equipment.DefensePercent();
            result.baseAttack = character.attack;
            result.bonusAttack = character.equipment.AttackBonus();
            result.effectiveAttack = character.EffectiveAttack();
        }
        return result;
    }
}

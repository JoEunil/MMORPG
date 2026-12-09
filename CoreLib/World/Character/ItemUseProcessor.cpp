module;
#include <algorithm>
#include <variant>
#include <cstdint>
#include <optional>

module Core.World.Character.ItemUseProcessor;

import Core.World.Storage.ZoneCharacterStorage;
import Core.Interface.IInventoryOperations;
import Core.Data.ItemData;
import Core.Data.PotionType;

namespace Core {
    std::optional<ItemUseResponseBody> ItemUseProcessor::Process(uint64_t sessionID, const ItemUseRequestBody& request) {
        auto* character = characters.Find(sessionID);
        if (!character)
            return std::nullopt;
        const auto outcome = Apply(*character, request);
        if (outcome.changed)
            characters.AddToDirtyList(*character);
        return outcome.response;
    }

    ItemUseOutcome ItemUseProcessor::Apply(CharacterState& character, const ItemUseRequestBody& request) {
        ItemUseResponseBody result{
            .requestID = request.requestID,
            .itemID = request.itemID,
            .status = static_cast<uint8_t>(ItemUseStatus::Invalid),
            .remainingQuantity = 0,
            .cooldownRemainingTicks = 0
        };
        if (request.requestID == 0 || request.itemID == 0)
            return ItemUseOutcome{.response = result};
        auto& state = character.itemUse;
        const auto& previous = state.lastResponse;
        if (request.requestID == previous.requestID) {
            if (request.itemID == previous.itemID)
                return ItemUseOutcome{.response = previous};
            return ItemUseOutcome{.response = result};
        }
        if (request.requestID < previous.requestID) {
            result.status = static_cast<uint8_t>(ItemUseStatus::StaleRequest);
            return ItemUseOutcome{.response = result};
        }
        const auto* item = Data::FindItem(request.itemID);
        const auto* potion = item == nullptr ? nullptr : std::get_if<Data::ItemDataPotion>(&item->details);
        ItemUseOutcome outcome{.response = result};
        outcome.response.status = static_cast<uint8_t>(ItemUseStatus::Unsupported);
        if (potion != nullptr) {
            switch (potion->type) {
            case Data::PotionType::HP:
                outcome = ApplyHPPotion(character, request, *potion);
                break;
            case Data::PotionType::MP:
                outcome = ApplyMPPotion(character, request, *potion);
                break;
            default:
                break;
            }
        }
        state.lastResponse = outcome.response;
        return outcome;
    }

    ItemUseOutcome ItemUseProcessor::ApplyHPPotion(CharacterState& character,
        const ItemUseRequestBody& request, const Data::ItemDataPotion& potion) {
        const auto outcome = ConsumePotion(character, request, potion, character.hp >= character.maxHp);
        if (outcome.changed)
            character.hp = static_cast<int>(std::min(static_cast<int64_t>(character.maxHp), static_cast<int64_t>(character.hp) + potion.recovery));
        return outcome;
    }

    ItemUseOutcome ItemUseProcessor::ApplyMPPotion(CharacterState& character,
        const ItemUseRequestBody& request, const Data::ItemDataPotion& potion) {
        const auto outcome = ConsumePotion(character, request, potion, character.mp >= character.maxMp);
        if (outcome.changed)
            character.mp = static_cast<int>(std::min(static_cast<int64_t>(character.maxMp), static_cast<int64_t>(character.mp) + potion.recovery));
        return outcome;
    }

    ItemUseOutcome ItemUseProcessor::ConsumePotion(CharacterState& character,
        const ItemUseRequestBody& request, const Data::ItemDataPotion& potion, bool resourceFull) {
        ItemUseResponseBody result{
            .requestID = request.requestID,
            .itemID = request.itemID,
            .status = static_cast<uint8_t>(ItemUseStatus::Invalid),
            .remainingQuantity = 0,
            .cooldownRemainingTicks = 0
        };
        bool changed = false;
        auto& cooldown = character.itemUse.cooldownTicks[static_cast<std::size_t>(potion.type)];
        result.cooldownRemainingTicks = cooldown;
        if (character.hp <= 0)
            result.status = static_cast<uint8_t>(ItemUseStatus::Dead);
        else if (resourceFull)
            result.status = static_cast<uint8_t>(ItemUseStatus::ResourceFull);
        else if (cooldown != 0)
            result.status = static_cast<uint8_t>(ItemUseStatus::Cooldown);
        else if (!inventory)
            result.status = static_cast<uint8_t>(ItemUseStatus::StorageFailure);
        else {
            const auto consumed = inventory->ConsumeItem(character.characterID, request.itemID);
            result.remainingQuantity = consumed.remainingQuantity;
            switch (consumed.status) {
            case ItemOperationStatus::Success:
                cooldown = potion.cooldownTicks;
                character.dirtyBit |= CharacterDirty::Hp | CharacterDirty::Mp;
                changed = true;
                result.status = static_cast<uint8_t>(ItemUseStatus::Success);
                result.cooldownRemainingTicks = cooldown;
                break;
            case ItemOperationStatus::Missing:
                result.status = static_cast<uint8_t>(ItemUseStatus::Missing);
                break;
            case ItemOperationStatus::Busy:
                result.status = static_cast<uint8_t>(ItemUseStatus::Busy);
                break;
            default:
                result.status = static_cast<uint8_t>(ItemUseStatus::StorageFailure);
                break;
            }
        }
        return ItemUseOutcome{.response = result, .changed = changed};
    }
}

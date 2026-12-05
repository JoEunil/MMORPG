#include "pch.h"
#include "ItemUseProcessor.h"
#include "../Storage/ZoneCharacterStorage.h"
#include "../../Interface/IInventoryOperations.h"
#include "../../Data/ItemData.h"
#include <algorithm>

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
            .status = 0,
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
            result.status = 7;
            return ItemUseOutcome{.response = result};
        }
        const auto* item = Data::FindItem(request.itemID);
        const auto* potion = item == nullptr ? nullptr : std::get_if<Data::ItemDataPotion>(&item->details);
        ItemUseOutcome outcome{.response = result};
        outcome.response.status = 9;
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
            character.hp = static_cast<int>((std::min)(static_cast<int64_t>(character.maxHp), static_cast<int64_t>(character.hp) + potion.recovery));
        return outcome;
    }

    ItemUseOutcome ItemUseProcessor::ApplyMPPotion(CharacterState& character,
        const ItemUseRequestBody& request, const Data::ItemDataPotion& potion) {
        const auto outcome = ConsumePotion(character, request, potion, character.mp >= character.maxMp);
        if (outcome.changed)
            character.mp = static_cast<int>((std::min)(static_cast<int64_t>(character.maxMp), static_cast<int64_t>(character.mp) + potion.recovery));
        return outcome;
    }

    ItemUseOutcome ItemUseProcessor::ConsumePotion(CharacterState& character,
        const ItemUseRequestBody& request, const Data::ItemDataPotion& potion, bool resourceFull) {
        ItemUseResponseBody result{
            .requestID = request.requestID,
            .itemID = request.itemID,
            .status = 0,
            .remainingQuantity = 0,
            .cooldownRemainingTicks = 0
        };
        bool changed = false;
        auto& cooldown = character.itemUse.cooldownTicks[static_cast<std::size_t>(potion.type)];
        result.cooldownRemainingTicks = cooldown;
        if (character.hp <= 0)
            result.status = 2;
        else if (resourceFull)
            result.status = 3;
        else if (cooldown != 0)
            result.status = 4;
        else if (!inventory)
            result.status = 8;
        else {
            const auto consumed = inventory->ConsumeItem(character.characterID, request.itemID);
            result.remainingQuantity = consumed.remainingQuantity;
            switch (consumed.status) {
            case ItemOperationStatus::Success:
                cooldown = potion.cooldownTicks;
                character.dirtyBit |= CharacterDirty::Hp | CharacterDirty::Mp;
                changed = true;
                result.status = 1;
                result.cooldownRemainingTicks = cooldown;
                break;
            case ItemOperationStatus::Missing:
                result.status = 5;
                break;
            case ItemOperationStatus::Busy:
                result.status = 6;
                break;
            default:
                result.status = 8;
                break;
            }
        }
        return ItemUseOutcome{.response = result, .changed = changed};
    }
}

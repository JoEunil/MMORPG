module;
#include <cstring>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

module Core.Cache.CacheCommandSender;

import Core.World.Character.CharacterState;
import Core.Interface.IMessageQueue;
import Core.LoggerGlobal;
import Core.Cache.Message;
import Core.Cache.MessageTypes;
import Core.Cache.MessageWriter;

namespace Core {
    bool CacheCommandSender::IsReady() const {
        if (queue == nullptr) {
            sysLogger->LogError("CacheCommandSender", "message queue not initialized", {{"func", __func__}});
            return false;
        }
        if (writer == nullptr) {
            sysLogger->LogError("CacheCommandSender", "message writer not initialized", {{"func", __func__}});
            return false;
        }
        if (messagePool == nullptr) {
            sysLogger->LogError("CacheCommandSender", "message pool not initialized", {{"func", __func__}});
            return false;
        }
        return true;
    }

    Base::EnqueueResult CacheCommandSender::EnqueueCharacterStateUpdate(uint64_t sessionID, const CharacterState& character) const {
        if (queue == nullptr || writer == nullptr) {
            errorLogger->LogError("CacheCommandSender", "character state sender not initialized", {{"func", __func__}, {"sessionID", sessionID}, {"characterID",
                character.characterID}});
            return Base::EnqueueResult::Rejected;
        }
        Message msg(sizeof(MsgStruct<MsgCharacterStateUpdateBody>));
        const MsgCharacterStateUpdateBody body{.charID = character.characterID,
            .profileId = character.profileId,
            .attack = character.attack,
            .level = character.level,
            .exp = character.exp,
            .hp = character.hp,
            .mp = character.mp,
            .maxHp = character.maxHp,
            .maxMp = character.maxMp,
            .dir = character.dir,
            .x = character.x,
            .y = character.y,
            .lastZone = static_cast<uint8_t>(character.lastZone)};
        if (!writer->Write(msg, MsgHeader{.sessionID = sessionID, .messageType = MSG_CHARACTER_STATE_UPDATE}, body)) {
            errorLogger->LogError("CacheCommandSender", "could not encode character state", {{"func", __func__}, {"sessionID", sessionID}, {"characterID", character.characterID}});
            return Base::EnqueueResult::Rejected;
        }
        const auto result = queue->EnqueueMessage(&msg);
        if (result != Base::EnqueueResult::Rejected)
            return result;

        std::vector<std::byte> bytes(msg.GetLength());
        std::memcpy(bytes.data(), msg.GetBuffer(), bytes.size());
        errorLogger->LogError("CacheCommandSender", "character state queue rejected", {{"func", __func__}, {"sessionID", sessionID}, {"character state update message", bytes}});
        return Base::EnqueueResult::Rejected;
    }

    Base::EnqueueResult CacheCommandSender::EnqueueGoldDeposit(uint64_t sessionID, uint64_t characterID, uint64_t gold) const {
        if (queue == nullptr || writer == nullptr)
            return Base::EnqueueResult::Rejected;
        Message msg(sizeof(MsgStruct<MsgCurrencyDepositBody>));
        const MsgCurrencyDepositBody body{.characterID = characterID, .gold = gold};
        if (!writer->Write(msg, MsgHeader{.sessionID = sessionID, .messageType = MSG_CURRENCY_DEPOSIT}, body))
            return Base::EnqueueResult::Rejected;
        return queue->EnqueueMessage(&msg);
    }

    template <typename Body> Base::EnqueueResult CacheCommandSender::EnqueuePooled(uint64_t sessionID, uint16_t messageType, const Body& body) const {
        if (queue == nullptr || writer == nullptr || messagePool == nullptr)
            return Base::EnqueueResult::Rejected;
        auto message = messagePool->AcquireScoped();
        if (!message || !writer->Write(*message, MsgHeader{.sessionID = sessionID, .messageType = messageType}, body))
            return Base::EnqueueResult::Rejected;
        return queue->EnqueueMessage(message.get());
    }

    Base::EnqueueResult CacheCommandSender::EnqueueCharacterList(uint64_t sessionID, uint8_t channelID, uint64_t userID) const {
        return EnqueuePooled(sessionID, MSG_CHARACTER_LIST_REQ, MsgCharacterListReqBody{.channelID = channelID, .userID = userID});
    }

    Base::EnqueueResult CacheCommandSender::EnqueueCharacterState(uint64_t sessionID, uint8_t channelID, uint64_t userID, uint64_t characterID) const {
        return EnqueuePooled(sessionID, MSG_CHARACTER_STATE_REQ, MsgCharacterStateReqBody{.channelID = channelID, .userID = userID, .characterID = characterID});
    }

    Base::EnqueueResult CacheCommandSender::EnqueueProfileRename(uint64_t sessionID, uint32_t profileID, std::string_view name) const {
        MsgProfileRenameBody body{};
        if (name.empty() || name.size() >= sizeof(body.name))
            return Base::EnqueueResult::Rejected;
        body.profileId = profileID;
        std::memcpy(body.name, name.data(), name.size());
        return EnqueuePooled(sessionID, MSG_PROFILE_RENAME, body);
    }

    Base::EnqueueResult CacheCommandSender::EnqueueInventory(uint64_t sessionID, uint64_t characterID) const {
        return EnqueuePooled(sessionID, MSG_INVENTORY_REQ, MsgInventoryReqBody{.characterID = characterID});
    }

    Base::EnqueueResult CacheCommandSender::EnqueueGoldBalance(const CharacterRequestContext& context) const {
        const auto& [sessionID, characterID, requestID] = context;
        return EnqueuePooled(sessionID, MSG_CURRENCY_REQ, MsgCurrencyReqBody{.characterID = characterID, .requestID = requestID});
    }

    Base::EnqueueResult CacheCommandSender::EnqueueDiamondBalance(const CharacterRequestContext& context) const {
        const auto& [sessionID, characterID, requestID] = context;
        return EnqueuePooled(sessionID, MSG_DIAMOND_REQ, MsgDiamondReqBody{.characterID = characterID, .requestID = requestID});
    }

    Base::EnqueueResult CacheCommandSender::EnqueueBazaarBuy(const CharacterRequestContext& context, uint64_t listingID) const {
        const auto& [sessionID, characterID, requestID] = context;
        return EnqueuePooled(sessionID, MSG_BAZAAR_BUY, MsgBazaarBuyBody{.characterID = characterID, .listingID = listingID, .requestID = requestID});
    }

    Base::EnqueueResult CacheCommandSender::EnqueueBazaarRegister(const CharacterRequestContext& context, uint16_t quantity, uint64_t totalDiamondPrice,
        uint8_t inventorySlot) const {
        const auto& [sessionID, characterID, requestID] = context;
        return EnqueuePooled(sessionID, MSG_BAZAAR_REGISTER, MsgBazaarRegisterBody{
            .characterID = characterID,
            .itemID = 0,
            .quantity = quantity,
            .price = totalDiamondPrice,
            .requestID = requestID,
            .inventorySlot = inventorySlot
        });
    }

    Base::EnqueueResult CacheCommandSender::EnqueueBazaarOutboxList(const CharacterRequestContext& context) const {
        const auto& [sessionID, characterID, requestID] = context;
        return EnqueuePooled(sessionID, MSG_BAZAAR_OUTBOX_LIST, MsgBazaarOutboxListBody{.characterID = characterID, .requestID = requestID});
    }

    Base::EnqueueResult CacheCommandSender::EnqueueBazaarCheckOutbox(const CharacterRequestContext& context) const {
        const auto& [sessionID, characterID, requestID] = context;
        return EnqueuePooled(sessionID, MSG_BAZAAR_CHECK_OUTBOX, MsgBazaarCheckOutboxBody{.characterID = characterID, .requestID = requestID});
    }

    Base::EnqueueResult CacheCommandSender::EnqueueBazaarCancelListing(const CharacterRequestContext& context, uint64_t listingID) const {
        const auto& [sessionID, characterID, requestID] = context;
        return EnqueuePooled(sessionID, MSG_BAZAAR_CANCEL_LISTING, MsgBazaarCancelListingBody{.characterID = characterID, .listingID = listingID, .requestID = requestID});
    }

    Base::EnqueueResult CacheCommandSender::EnqueueBazaarClaim(const CharacterRequestContext& context, uint64_t listingID) const {
        const auto& [sessionID, characterID, requestID] = context;
        return EnqueuePooled(sessionID, MSG_BAZAAR_CLAIM, MsgBazaarClaimBody{.characterID = characterID, .listingID = listingID, .requestID = requestID});
    }

    Base::EnqueueResult CacheCommandSender::EnqueueBazaarMyList(const CharacterRequestContext& context) const {
        const auto& [sessionID, characterID, requestID] = context;
        return EnqueuePooled(sessionID, MSG_BAZAAR_MY_LIST, MsgBazaarMyListBody{.requestID = requestID, .characterID = characterID});
    }

    Base::EnqueueResult CacheCommandSender::EnqueueBazaarSearch(uint64_t sessionID, uint32_t requestID, uint16_t itemType, uint16_t page) const {
        return EnqueuePooled(sessionID, MSG_BAZAAR_SEARCH, MsgBazaarSearchBody{.requestID = requestID, .item_type = itemType, .page = page});
    }
}

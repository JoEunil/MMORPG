module;
#include <cstdint>

module Core.World.Session.Transition;
import <limits>;
import <utility>;
import <optional>;
import <memory>;

import Core.World.Session.ZoneTransfer;
import Core.World.Config;

namespace Core {
    void SessionZoneTransition::UpdateOwnership(uint16_t destinationID) {
        zoneID = destinationID;
        ++ownershipEpoch;
    }

    bool SessionZoneTransition::MatchesTransfer(const std::shared_ptr<ZoneTransfer>& transfer, uint16_t targetZoneID, bool returning) const {
        return transfer && pendingTransfer == transfer && MatchesOwnership(transfer->sourceZoneID, transfer->ownershipEpoch) &&
            returning == (targetZoneID == transfer->sourceZoneID);
    }

    std::shared_ptr<ZoneTransfer> SessionZoneTransition::TakePendingTransfer() {
        return std::exchange(pendingTransfer, {});
    }

    std::optional<uint16_t> SessionZoneTransition::RouteProfileVersion(uint32_t profileID, uint32_t version) {
        if (pendingTransfer) {
            pendingTransfer->character.UpdateProfileVersion(profileID, version);
            return std::nullopt;
        }
        return zoneID;
    }

    std::optional<uint64_t> SessionZoneTransition::PrepareBootstrap(uint16_t expectedZoneID, uint64_t expectedEpoch) {
        if (!MatchesOwnership(expectedZoneID, expectedEpoch) || pendingTransfer)
            return std::nullopt;
        if (bootstrapSequence == std::numeric_limits<uint64_t>::max())
            return std::nullopt;
        return ++bootstrapSequence;
    }

    bool SessionZoneTransition::CompleteLobbyEntry(uint16_t destinationID, uint64_t expectedEpoch) {
        if (zoneID != 0 || ownershipEpoch != expectedEpoch)
            return false;
        UpdateOwnership(destinationID);
        return true;
    }

    std::optional<LobbyEntryRequest> SessionZoneTransition::GetLobbyEntry(uint64_t characterID) const {
        if (zoneID != 0 || ownershipEpoch == std::numeric_limits<uint64_t>::max())
            return std::nullopt;
        return LobbyEntryRequest{.characterID = characterID, .ownershipEpoch = ownershipEpoch};
    }

    RespawnRequest::Status SessionZoneTransition::CheckRespawn(uint16_t expectedZoneID, uint64_t expectedEpoch) const {
        if (zoneID != expectedZoneID)
            return RespawnRequest::Status::Ignored;
        if (pendingTransfer && pendingTransfer->IsRespawn() && ownershipEpoch == expectedEpoch)
            return RespawnRequest::Status::Ignored;
        if (pendingTransfer || expectedEpoch == std::numeric_limits<uint64_t>::max())
            return RespawnRequest::Status::Rejected;
        // 제약: 같은 epoch의 요청이 둘 이상 들어오면 먼저 처리된 것만 반영한다. 뒤의 것은 epoch이 이미 올라 있으므로 응답 없이 버린다.
        //       지난 epoch의 요청은 클라이언트가 Zone 변경 응답을 받기 전에 보낸 것이다. 응답은 이미 가는 중이다.
        if (ownershipEpoch > expectedEpoch)
            return RespawnRequest::Status::Ignored;
        return ownershipEpoch == expectedEpoch ? RespawnRequest::Status::Ready : RespawnRequest::Status::Rejected;
    }

    bool SessionZoneTransition::CompleteTownRespawn(uint64_t expectedEpoch) {
        if (zoneID != TOWN_ZONE_ID || pendingTransfer || expectedEpoch == std::numeric_limits<uint64_t>::max() || ownershipEpoch != expectedEpoch)
            return false;
        UpdateOwnership(TOWN_ZONE_ID);
        return true;
    }

    bool SessionZoneTransition::CheckAction(uint16_t expectedZoneID, uint64_t expectedEpoch) const {
        return zoneID != 0 && ownershipEpoch != 0 && !pendingTransfer && MatchesOwnership(expectedZoneID, expectedEpoch);
    }

    bool SessionZoneTransition::BeginTransfer(const std::shared_ptr<ZoneTransfer>& transfer) {
        if (!transfer || zoneID == 0 || !MatchesOwnership(transfer->sourceZoneID, transfer->ownershipEpoch) || pendingTransfer)
            return false;
        pendingTransfer = transfer;
        return true;
    }

    void SessionZoneTransition::CancelTransfer(const std::shared_ptr<ZoneTransfer>& transfer) {
        if (pendingTransfer == transfer)
            pendingTransfer.reset();
    }

    std::optional<ZoneTransfer> SessionZoneTransition::ReadTransfer(const std::shared_ptr<ZoneTransfer>& transfer, uint16_t targetZoneID, bool returning) const {
        if (!MatchesTransfer(transfer, targetZoneID, returning))
            return std::nullopt;
        // 이름 변경이 전환 기록을 바꿀 수 있으므로, 입장 처리에는 복사본을 넘긴다.
        return *transfer;
    }

    bool SessionZoneTransition::CompleteTransfer(const std::shared_ptr<ZoneTransfer>& transfer, uint16_t targetZoneID, bool returning) {
        if (!MatchesTransfer(transfer, targetZoneID, returning))
            return false;
        pendingTransfer.reset();
        if (!returning)
            UpdateOwnership(targetZoneID);
        return true;
    }

    std::optional<uint16_t> SessionZoneTransition::GetBootstrapZone(uint64_t expectedEpoch) const {
        if (zoneID == 0 || ownershipEpoch == 0 || pendingTransfer || ownershipEpoch != expectedEpoch)
            return std::nullopt;
        return zoneID;
    }
}

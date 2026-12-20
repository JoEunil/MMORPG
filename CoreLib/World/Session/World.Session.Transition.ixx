module;
#include <cstdint>

export module Core.World.Session.Transition;
import <memory>;
import <optional>;

import Core.World.Session.ZoneTransfer;

export namespace Core {
    struct LobbyEntryRequest {
        uint64_t characterID = 0;
        uint64_t ownershipEpoch = 0;
    };
    struct ZoneRequestRoute {
        uint16_t zoneID = 0;
        uint64_t ownershipEpoch = 0;
        bool alreadyPending = false; // 같은 부활 전환이 이미 진행 중이다. 새로 요청하지 않는다.
        bool resync = false; // 이미 처리된 요청이다. 현재 상태를 다시 보낸다.
    };
    struct RespawnRequest {
        enum class Status {
            Ignored,
            Rejected,
            Ready
        };

        Status status = Status::Ignored;
        uint64_t characterID = 0;
    };

    // 세션이 어느 Zone에 속하는지 관리한다. SessionManager가 세션 샤드 락을 잡은 채 접근한다.
    // - ownershipEpoch: 소유 Zone이 바뀔 때마다(로비 진입, Zone 이동 완료, 마을 부활) 1씩 오른다.
    //   클라이언트는 요청마다 마지막으로 받은 epoch을 싣고, 서버는 현재 값과 다르면 오래된 요청으로 본다.
    // - pendingTransfer: Zone 이동이 진행되는 동안 이동 기록을 들고 있다. 이 동안에는 행동 요청을 받지 않는다.
    // - bootstrapSequence: bootstrap 스냅샷마다 올리는 번호. 스냅샷에 bootstrapID로 실어 어느 요청의 응답인지 구분하게 한다.
    class SessionZoneTransition {
        uint16_t zoneID = 0;
        uint64_t ownershipEpoch = 0;
        std::shared_ptr<ZoneTransfer> pendingTransfer;
        uint64_t bootstrapSequence = 0;

        void UpdateOwnership(uint16_t destinationID);
        bool MatchesTransfer(const std::shared_ptr<ZoneTransfer>& transfer, uint16_t targetZoneID, bool returning) const;
        bool MatchesOwnership(uint16_t expectedZoneID, uint64_t expectedEpoch) const {
            return zoneID == expectedZoneID && ownershipEpoch == expectedEpoch;
        }

      public:
        ZoneRequestRoute GetOwnership() const { return ZoneRequestRoute{.zoneID = zoneID, .ownershipEpoch = ownershipEpoch}; }
        void ResetForAuth() { zoneID = 0; }
        std::shared_ptr<ZoneTransfer> TakePendingTransfer();
        std::optional<uint16_t> RouteProfileVersion(uint32_t profileID, uint32_t version);
        std::optional<uint64_t> PrepareBootstrap(uint16_t expectedZoneID, uint64_t expectedEpoch, bool resendZoneChange);
        bool CompleteLobbyEntry(uint16_t destinationID, uint64_t expectedEpoch);
        std::optional<LobbyEntryRequest> GetLobbyEntry(uint64_t characterID) const;
        RespawnRequest::Status CheckRespawn(uint16_t expectedZoneID, uint64_t expectedEpoch) const;
        bool CompleteTownRespawn(uint64_t expectedEpoch);
        bool CheckAction(uint16_t expectedZoneID, uint64_t expectedEpoch, std::optional<ZoneRequestRoute>& resync) const;
        bool BeginTransfer(const std::shared_ptr<ZoneTransfer>& transfer);
        void CancelTransfer(const std::shared_ptr<ZoneTransfer>& transfer);
        std::optional<ZoneTransfer> ReadTransfer(const std::shared_ptr<ZoneTransfer>& transfer, uint16_t targetZoneID, bool returning) const;
        bool CompleteTransfer(const std::shared_ptr<ZoneTransfer>& transfer, uint16_t targetZoneID, bool returning);
        std::optional<ZoneRequestRoute> GetRespawnRoute(uint64_t expectedEpoch) const;
        std::optional<ZoneRequestRoute> GetBootstrapRoute(uint64_t expectedEpoch) const;
    };
}

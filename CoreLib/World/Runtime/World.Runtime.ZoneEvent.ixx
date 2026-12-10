module;
#include <cstdint>

export module Core.World.Runtime.ZoneEvent;
import <memory>;
import <variant>;

import Core.Interface.IPacketView;
import Core.World.Runtime.ZoneEventRouter.IZoneRequestQueue;
import Core.World.Session.ZoneTransfer;

export namespace Core {
    struct ZonePacketEvent {
        std::unique_ptr<IPacketView, PacketViewDeleter> packet;
    };

    struct ZoneTransferEvent {
        std::shared_ptr<ZoneTransfer> transfer;
    };

    struct ZoneTransferRejectedEvent {
        std::shared_ptr<ZoneTransfer> transfer;
    };

    struct ZoneProfileVersionEvent {
        ProfileVersionUpdate update;
    };

    struct ZoneBootstrapEvent {
        uint64_t sessionID = 0;
        uint64_t ownershipEpoch = 0;
        bool resendZoneChange = false;
    };

    struct ZoneLobbyEntryEvent {
        uint64_t sessionID = 0;
        uint64_t ownershipEpoch = 0;
    };

    struct ZoneRespawnEvent {
        uint64_t sessionID = 0;
        uint64_t ownershipEpoch = 0;
    };

    // ZoneEvent가 아니다. Zone마다 둔 Disconnect 전용 큐로 보낸다.
    struct ZoneDisconnectEvent {
        uint64_t sessionID = 0;
        uint64_t ownershipEpoch = 0;
    };

    using ZoneEvent = std::variant<ZonePacketEvent, ZoneTransferEvent, ZoneTransferRejectedEvent,
        ZoneProfileVersionEvent, ZoneBootstrapEvent, ZoneLobbyEntryEvent, ZoneRespawnEvent>;

}

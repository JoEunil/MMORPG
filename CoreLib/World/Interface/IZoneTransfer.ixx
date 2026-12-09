module;
#include <cstdint>
#include <memory>

export module Core.World.Interface.IZoneTransfer;

import Core.World.Session.ZoneTransfer;

export namespace Core {
    class IZoneTransfer {
    public:
        virtual ~IZoneTransfer() = default;
        virtual uint16_t FindDestination(uint16_t sourceZoneID, float x, float y) const = 0;
        virtual bool TryEnqueueTransfer(uint16_t destinationID, const std::shared_ptr<ZoneTransfer>& transfer) = 0;
        virtual bool TryEnqueueTransferRejected(const std::shared_ptr<ZoneTransfer>& transfer) = 0;
        virtual void EnqueueLobbyReturn(const std::shared_ptr<ZoneTransfer>& transfer) = 0;
    };
}

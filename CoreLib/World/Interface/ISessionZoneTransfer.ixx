module;

export module Core.World.Interface.ISessionZoneTransfer;
import <memory>;

import Core.World.Session.ZoneTransfer;

export namespace Core {
    class ISessionZoneTransfer {
    public:
        virtual ~ISessionZoneTransfer() = default;
        virtual bool BeginZoneTransfer(const std::shared_ptr<ZoneTransfer>& transfer) = 0;
        virtual void CancelZoneTransfer(const std::shared_ptr<ZoneTransfer>& transfer) = 0;
    };
}

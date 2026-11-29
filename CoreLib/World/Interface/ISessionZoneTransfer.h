#pragma once

#include <memory>

namespace Core {
    struct ZoneTransfer;

    class ISessionZoneTransfer {
    public:
        virtual ~ISessionZoneTransfer() = default;
        virtual bool BeginZoneTransfer(const std::shared_ptr<ZoneTransfer>& transfer) = 0;
        virtual void CancelZoneTransfer(const std::shared_ptr<ZoneTransfer>& transfer) = 0;
    };
}

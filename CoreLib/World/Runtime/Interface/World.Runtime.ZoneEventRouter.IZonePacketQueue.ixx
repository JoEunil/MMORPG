module;
#include <cstdint>

export module Core.World.Runtime.ZoneEventRouter.IZonePacketQueue;
import <memory>;

import Core.Interface.IPacketView;

export namespace Core {
    class IZonePacketQueue {
    public:
        virtual ~IZonePacketQueue() = default;
        virtual bool TryEnqueuePacket(uint16_t zoneID, std::unique_ptr<IPacketView, PacketViewDeleter> packet) = 0;
    };
}

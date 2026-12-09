module;
#include <cstdint>
#include <memory>

export module Core.World.Interface.IZonePacketQueue;

export import Core.Interface.IPacketView;

export namespace Core {
    class IZonePacketQueue {
    public:
        virtual ~IZonePacketQueue() = default;
        virtual bool TryEnqueuePacket(uint16_t zoneID, std::unique_ptr<IPacketView, PacketViewDeleter> packet) = 0;
    };
}

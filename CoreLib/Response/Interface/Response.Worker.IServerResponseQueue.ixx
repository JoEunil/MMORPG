module;
#include <cstdint>

export module Core.Response.Worker.IServerResponseQueue;
import <memory>;

import Core.Interface.IPacket;

export namespace Core {
    class IServerResponseQueue {
      public:
        virtual ~IServerResponseQueue() = default;
        virtual bool Enqueue(uint64_t sessionID, std::unique_ptr<IPacket, PacketDeleter> packet) = 0;
        // 응답 패킷이 없어도 연결은 닫는다.
        virtual bool EnqueueThenClose(uint64_t sessionID, std::unique_ptr<IPacket, PacketDeleter> packet) = 0;
        virtual bool EnqueueZoneChange(uint64_t sessionID, std::unique_ptr<IPacket, PacketDeleter> packet, uint16_t zoneID, uint64_t ownershipEpoch) = 0;
    };
}

module;
#include <WinSock2.h>
#include <cstdint>

export module Core.Interface.INetworkSender;
import <memory>;
import <vector>;

import Core.Interface.IPacket;

export namespace Core {
    using PacketChunks = std::vector<std::shared_ptr<IPacket>>;

    class INetworkSender {
    public:
        virtual ~INetworkSender() = default;
        virtual void SendData(uint64_t sessionID, std::shared_ptr<IPacket> packet) = 0;
        // 정책: chunk 목록은 같은 패킷을 받는 세션들이 함께 쓴다. 세션마다 목록을 복사하지 않는다.
        virtual void SendDataChunks(uint64_t sessionID, std::shared_ptr<IPacket> header, std::shared_ptr<const PacketChunks> chunks) = 0;
        virtual void SendDataUnique(uint64_t sessionID, std::unique_ptr<IPacket, PacketDeleter> packet) = 0;
        virtual void CloseAfterSend(uint64_t sessionID) = 0;
    };
}

module;
#include <WinSock2.h>
#include <memory>
#include <cstdint>
#include <vector>

export module Core.Interface.INetworkSender;

export import Core.Interface.IPacket;

export namespace Core {
    class INetworkSender {
    public:
        virtual ~INetworkSender() = default;
        virtual void SendData(uint64_t sessionID, std::shared_ptr<IPacket> packet) = 0;
        virtual void SendDataChunks(uint64_t sessionID, std::shared_ptr<IPacket> packet, std::vector<std::shared_ptr<IPacket>>& chunks) = 0;
        virtual void SendDataUnique(uint64_t sessionID, std::unique_ptr<IPacket, PacketDeleter> packet) = 0;
    };
}

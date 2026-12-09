module;
#include <memory>

export module Core.Interface.IPacketPool;

export import Core.Interface.IPacket;

export namespace Core {
    class IPacketPool {
    public:
        virtual ~IPacketPool() = default;
        virtual std::shared_ptr<IPacket> Acquire() = 0;
        virtual std::unique_ptr<Core::IPacket, Core::PacketDeleter> AcquireUnique() = 0;
        virtual void Return(IPacket* packet) = 0;
    };
}

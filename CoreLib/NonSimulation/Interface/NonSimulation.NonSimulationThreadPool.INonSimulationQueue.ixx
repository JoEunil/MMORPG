module;
#include <cstdint>

export module Core.NonSimulation.NonSimulationThreadPool.INonSimulationQueue;
import <memory>;

import Core.Interface.IPacketView;

export namespace Core {
    class INonSimulationQueue {
    public:
        virtual ~INonSimulationQueue() = default;
        virtual void EnqueuePacket(std::unique_ptr<IPacketView, PacketViewDeleter> packet) = 0;
        virtual void EnqueueDisconnect(uint64_t sessionID) = 0;
    };
}

module;

export module Core.Packet.Dispatcher;
import <memory>;

import Core.NonSimulation.ThreadPool.INonSimulationQueue;
import Core.World.Session.Manager.ISessionStatusReader;
import Core.Interface.IPacketView;
import Core.Interface.IPacketDispatcher;
import Core.World.Runtime.EventRouter.IZonePacketQueue;

export namespace Core {
    class PacketDispatcher : public IPacketDispatcher {
    public:
        PacketDispatcher(INonSimulationQueue& nonSimulationQueue, IZonePacketQueue& zonePackets,
            const ISessionStatusReader& sessions)
            : nonSimulationQueue(nonSimulationQueue), zonePackets(zonePackets), sessions(sessions) {}

        void Process(std::unique_ptr<IPacketView, PacketViewDeleter> pv) override;
        void Disconnect(uint64_t sessionID) override;
        uint8_t HealthCheck(uint64_t sessionID) override {
            return sessions.HealthCheck(sessionID);
        }

    private:
        INonSimulationQueue& nonSimulationQueue;
        IZonePacketQueue& zonePackets;
        const ISessionStatusReader& sessions;
    };
}

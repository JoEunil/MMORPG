module;

export module Core.Packet.PacketDispatcher;
import <memory>;
import Core.Initializer;

import Core.NonSimulation.NonSimulationThreadPool.INonSimulationQueue;
import Core.World.Session.SessionManager.ISessionStatusReader;
import Core.Interface.IPacketView;
import Core.Interface.IPacketDispatcher;
import Core.World.Runtime.ZoneEventRouter.IZonePacketQueue;
import Core.LoggerGlobal;
import Core.Interface.ILogger;

export namespace Core {
    class PacketDispatcher : public IPacketDispatcher {
        INonSimulationQueue* nonSimulationQueue = nullptr;
        IZonePacketQueue* zonePackets = nullptr;
        const ISessionStatusReader* sessions = nullptr;
        void Initialize(INonSimulationQueue& nonSimulation, IZonePacketQueue& packets, const ISessionStatusReader& reader) {
            nonSimulationQueue = &nonSimulation;
            zonePackets = &packets;
            sessions = &reader;
        }
        bool IsReady() const {
            if (sessions == nullptr) {
                sysLogger->LogError("PacketDispatcher", "session reader not initialized", {{"func", __func__}});
                return false;
            }
            if (nonSimulationQueue == nullptr) {
                sysLogger->LogError("PacketDispatcher", "non-simulation queue not initialized", {{"func", __func__}});
                return false;
            }
            if (zonePackets == nullptr) {
                sysLogger->LogError("PacketDispatcher", "zone packet queue not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;
    public:
        void Process(std::unique_ptr<IPacketView, PacketViewDeleter> pv) override;
        void Disconnect(uint64_t sessionID) override;
        uint8_t HealthCheck(uint64_t sessionID) override {
            return sessions->HealthCheck(sessionID);
        }
    };
}

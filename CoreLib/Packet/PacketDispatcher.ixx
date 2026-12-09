module;
#include <memory>

export module Core.Packet.PacketDispatcher;
import Core.Initializer.Declaration;

export import Core.NonSimulation.Interface.INonSimulationQueue;
export import Core.World.Interface.ISessionStatusReader;
export import Core.Interface.IPacketView;
export import Core.Interface.IPacketDispatcher;
export import Core.World.Interface.IZonePacketQueue;
export import Core.LoggerGlobal;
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

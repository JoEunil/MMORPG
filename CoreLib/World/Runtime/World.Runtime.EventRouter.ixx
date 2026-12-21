module;
#include <cstdint>

export module Core.World.Runtime.EventRouter;
import <array>;
import <atomic>;
import <memory>;
import <optional>;

import Core.World.Runtime.EventRouter.ISessionSnapshotReader;
import Core.World.Runtime.EventRouter.IZonePacketQueue;
import Core.World.Runtime.EventRouter.IZoneRequestQueue;
import Core.World.Runtime.EventRouter.IZoneTransfer;
export import :ZoneThread;
import Core.NonSimulation.ThreadPool.ILobbyReturnQueue;
export import :TickRunner;
import Core.Interface.IPacketView;
import Core.World.Runtime.Event;
import Core.World.Runtime.Handler;
import Core.World.Session.ZoneTransfer;
import Core.World.Config;
import Core.World.ZoneState;

export namespace Core {
    // 동기화: 다른 스레드는 Zone 상태를 직접 바꾸지 않고, 이 라우터로 해당 Zone 큐에 이벤트를 넣는다.
    class ZoneEventRouter final : public IZonePacketQueue, public IZoneRequestQueue, public IZoneTransfer, public ISessionSnapshotReader {
        struct ZoneEntry {
            ZoneState state;
            ZoneTickRunner tickRunner;
            ZoneThread worker;

            ZoneEntry(uint16_t zoneID, const ZoneStateDependencies& deps, ZoneHandler& handler)
                : state(zoneID, deps), tickRunner(state, handler, deps.perfCollector),
                  worker(zoneID, state, tickRunner, handler, deps.perfCollector) {}
        };
        std::array<std::unique_ptr<ZoneEntry>, ZONE_COUNT> zones;
        std::atomic<bool> acceptingTransfers = false;

        ILobbyReturnQueue& lobbyReturns;

        bool TryEnqueue(uint16_t zoneID, ZoneEvent& event);
        bool TryEnqueueDeferred(uint16_t zoneID, ZoneEvent& event);

    public:
        void Start();
        void Stop();

        ZoneEventRouter(const ZoneStateDependencies& deps, ZoneHandler& handler, ILobbyReturnQueue& lobbyReturns);
        ~ZoneEventRouter() override;
        std::optional<SessionSnapshotView> ReadSessionSnapshot(uint16_t zoneID) const override;
        bool TryEnqueuePacket(uint16_t zoneID, std::unique_ptr<IPacketView, PacketViewDeleter> packet) override;
        bool TryEnqueueLobbyEntry(const ZoneSessionContext& context) override;
        bool TryEnqueueRespawn(const ZoneSessionContext& context) override;
        bool TryEnqueueBootstrap(const ZoneSessionContext& context, bool resendZoneChange) override;
        bool TryEnqueueProfileVersion(uint16_t zoneID, const ProfileVersionUpdate& update) override;
        bool TryEnqueueDisconnect(const ZoneSessionContext& context) override;
        uint16_t FindDestination(uint16_t sourceZoneID, float x, float y) const override;
        bool TryEnqueueTransfer(uint16_t destinationID, const std::shared_ptr<ZoneTransfer>& transfer) override;
        bool TryEnqueueTransferRejected(const std::shared_ptr<ZoneTransfer>& transfer) override;
        void EnqueueLobbyReturn(const std::shared_ptr<ZoneTransfer>& transfer) override;
    };
}

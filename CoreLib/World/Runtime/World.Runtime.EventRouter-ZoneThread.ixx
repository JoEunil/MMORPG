module;
#include <cstdint>

export module Core.World.Runtime.EventRouter:ZoneThread;
import <atomic>;
import <new>;
import <thread>;

import Core.World.Runtime.Event;
import Core.World.Config;
import Core.PerfCollector;
import Core.World.Runtime.Handler;
import Core.World.ZoneState;
import :TickRunner;
import Base.Queue.NonBlockingBackPressure;
import Base.Queue.MPMC;

export namespace Core {
    using ZoneEventQueue = Base::NonBlockingBackPressureQueue<ZoneEvent, ZONE_QUEUE_SIZE, ZONE_DEFER_QUEUE_SIZE>;
    // 이벤트 큐가 혼잡해도 접속 종료한 캐릭터를 저장하도록 Disconnect는 따로 받는다.
    using ZoneDisconnectQueue = Base::MPMCQueue<ZoneDisconnectEvent, ZONE_DISCONNECT_QUEUE_SIZE>;
}

namespace Core {
    class alignas(std::hardware_destructive_interference_size) ZoneThread {
    public:
        ZoneThread(uint16_t zoneID, ZoneState& zone, ZoneTickRunner& tickRunner, ZoneHandler& handler,
            CorePerfCollector& perfCollector)
            : zoneID(zoneID), handler(handler), zone(zone), tickRunner(tickRunner), perfCollector(perfCollector) {}
        ~ZoneThread();
        void Start();
        void Stop();
        bool Enqueue(ZoneEvent& event);
        bool EnqueueDeferred(ZoneEvent& event);
        bool EnqueueDisconnect(ZoneDisconnectEvent event);

    private:
        std::thread thread;
        ZoneEventQueue workQueue;
        ZoneDisconnectQueue disconnects;
        std::atomic<bool> running = false;
        const uint16_t zoneID;
        ZoneHandler& handler;
        ZoneState& zone;
        ZoneTickRunner& tickRunner;
        CorePerfCollector& perfCollector;

        bool CanEnqueue(const ZoneEvent& event) const;
        void WorkerFunc();
    };
}

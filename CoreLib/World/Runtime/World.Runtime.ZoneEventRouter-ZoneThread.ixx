module;
#include <cstdint>

// ZoneThread is a partition of the router's module and is not exported: only the router can name it,
// so its control functions can be public without a friend declaration.
export module Core.World.Runtime.ZoneEventRouter:ZoneThread;
import <atomic>;
import <thread>;

import Core.World.Runtime.ZoneEvent;
import Core.World.WorldConfig;
import Core.CorePerfCollector;
import Core.World.Runtime.ZoneHandler;
import Core.World.ZoneState;
import Core.World.Runtime.ZoneTickRunner;
import Base.Queue.NonBlockingBackPressure;
import Base.Queue.MPMC;

export namespace Core {
    using ZoneEventQueue = Base::NonBlockingBackPressureQueue<ZoneEvent, ZONE_QUEUE_SIZE, ZONE_DEFER_QUEUE_SIZE>;
    // 이벤트 큐가 혼잡해도 접속 종료한 캐릭터를 저장하도록 Disconnect는 따로 받는다.
    using ZoneDisconnectQueue = Base::MPMCQueue<ZoneDisconnectEvent, ZONE_DISCONNECT_QUEUE_SIZE>;
}

namespace Core {
    class alignas(std::hardware_destructive_interference_size) ZoneThread {
        std::thread thread;
        ZoneEventQueue workQueue;
        ZoneDisconnectQueue disconnects;
        std::atomic<bool> running = false;
        uint16_t zoneID = 0;
        ZoneHandler* handler = nullptr;
        ZoneState* zone = nullptr;
        ZoneTickRunner* tickRunner = nullptr;
        CorePerfCollector* perfCollector = nullptr;

        bool CanEnqueue(const ZoneEvent& event) const;
        void WorkerFunc();
    public:
        ~ZoneThread();
        void Initialize(ZoneState& state, ZoneTickRunner& runner, ZoneHandler& zoneHandler, CorePerfCollector& perf);
        bool IsReady() const;
        void Start();
        void Stop();
        bool Enqueue(ZoneEvent& event);
        bool EnqueueDeferred(ZoneEvent& event);
        bool EnqueueDisconnect(ZoneDisconnectEvent event);
    };
}

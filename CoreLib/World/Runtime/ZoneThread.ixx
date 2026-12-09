module;
#include <atomic>
#include <cstdint>
#include <thread>

// ZoneThread befriends ZoneEventRouter, so it is a partition of the router's module: a friend declaration
// only names the router's class when both belong to the same module.
export module Core.World.Runtime.ZoneEventRouter:ZoneThread;

export import Core.World.Runtime.ZoneEvent;
export import Core.World.WorldConfig;
import Core.CorePerfCollector;
import Core.World.Runtime.ZoneHandler;
import Core.World.ZoneState;
import Core.World.Runtime.ZoneTickRunner;
import Base.NonBlockingBackPressureQueue;

export namespace Core {
    using ZoneEventQueue = Base::NonBlockingBackPressureQueue<ZoneEvent, ZONE_QUEUE_SIZE, ZONE_DEFER_QUEUE_SIZE>;

    class alignas(std::hardware_destructive_interference_size) ZoneThread {
        std::thread thread;
        ZoneEventQueue workQueue;
        std::atomic<bool> running = false;
        uint16_t zoneID = 0;
        ZoneHandler* handler = nullptr;
        ZoneState* zone = nullptr;
        ZoneTickRunner* tickRunner = nullptr;
        CorePerfCollector* perfCollector = nullptr;

        void Initialize(ZoneState& state, ZoneTickRunner& runner, ZoneHandler& zoneHandler, CorePerfCollector& perf);
        bool IsReady() const;
        void Start();
        void Stop();
        bool CanEnqueue(const ZoneEvent& event) const;
        bool Enqueue(ZoneEvent& event);
        bool EnqueueDeferred(ZoneEvent& event);
        void WorkerFunc();

        friend class ZoneEventRouter;
    public:
        ~ZoneThread();
    };
}

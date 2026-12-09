module;
#include <cstddef>
#include <concepts>

export module Core.World.Runtime.ZoneTickRunner;

import Core.World.ZoneState;
import Core.World.Runtime.ZoneHandler;
import Core.CorePerfCollector;
import Core.World.Runtime.ZoneEvent;

export namespace Core {
    class ZoneTickRunner {
        ZoneState& zone;
        ZoneHandler& handler;
        CorePerfCollector& perf;

    public:
        ZoneTickRunner(ZoneState& state, ZoneHandler& eventHandler, CorePerfCollector& collector)
            : zone(state), handler(eventHandler), perf(collector) {}

        template <class Queue, class SelectSnapshot>
        size_t RunTick(Queue& queue, size_t maxEvents, SelectSnapshot selectSnapshot)
            requires requires(ZoneEvent& event) {{ queue.Dequeue(event) } -> std::same_as<bool>;}
        {
            zone.BeginTick();
            size_t processed = 0;
            size_t packets = 0;
            {
                ZoneEvent event;
                while (processed < maxEvents && queue.Dequeue(event)) {
                    ++processed;
                    packets += handler.ProcessEvent(zone, event);
                }
            }
            perf.AddPacketProcessCnt(zone.GetZoneID(), packets);
            zone.EndTick();
            zone.Publish(selectSnapshot());
            return processed;
        }

    };
}

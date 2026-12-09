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

        template <class Queue, class DisconnectQueue, class SelectSnapshot>
        size_t RunTick(Queue& queue, DisconnectQueue& disconnects, size_t maxEvents, SelectSnapshot selectSnapshot)
            requires requires(ZoneEvent& event, ZoneDisconnectEvent& disconnect) {
                { queue.Dequeue(event) } -> std::same_as<bool>;
                { disconnects.pop(disconnect) } -> std::same_as<bool>;
            }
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
            {
                // 이번 틱 이벤트 뒤에 모두 처리하고 다음 틱으로 미루지 않는다.
                ZoneDisconnectEvent disconnect;
                while (disconnects.pop(disconnect))
                    handler.ProcessDisconnect(zone, disconnect);
            }
            perf.AddPacketProcessCnt(zone.GetZoneID(), packets);
            zone.EndTick();
            zone.Publish(selectSnapshot());
            return processed;
        }

    };
}

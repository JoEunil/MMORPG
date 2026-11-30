#pragma once

#include <cstddef>
#include "../ZoneState.h"
#include "ZoneHandler.h"
#include "../../CorePerfCollector.h"

namespace Core {
    class ZoneTickRunner {
        ZoneState& zone;
        ZoneHandler& handler;
        CorePerfCollector& perf;

    public:
        ZoneTickRunner(ZoneState& state, ZoneHandler& eventHandler, CorePerfCollector& collector)
            : zone(state), handler(eventHandler), perf(collector) {}

        template <class Queue, class SelectSnapshot>
        size_t RunTick(Queue& queue, size_t maxEvents, SelectSnapshot selectSnapshot) {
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

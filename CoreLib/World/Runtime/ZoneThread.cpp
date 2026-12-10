module;
#include <windows.h>

module Core.World.Runtime.ZoneEventRouter;
import <variant>;
import <thread>;
import <atomic>;
import <chrono>;
import <sstream>;

import Core.World.Runtime.ZoneHandler;
import Core.World.Runtime.ZoneTickRunner;
import Core.CorePerfCollector;
import Core.LoggerGlobal;
import Core.World.ZoneState;
import Base.Queue.BackPressurePolicy;
import Core.World.Runtime.ZoneEvent;
import Core.World.WorldConfig;

namespace Core {
    ZoneThread::~ZoneThread() {
        Stop();
    }

    void ZoneThread::Initialize(ZoneState& state, ZoneTickRunner& runner, ZoneHandler& zoneHandler, CorePerfCollector& perf) {
        zoneID = state.GetZoneID();
        zone = &state;
        tickRunner = &runner;
        handler = &zoneHandler;
        perfCollector = &perf;
    }

    bool ZoneThread::IsReady() const {
        if (zone == nullptr) {
            sysLogger->LogError("ZoneThread", "zone state not initialized", {{"func", __func__}, {"zoneID", zoneID}});
            return false;
        }
        if (tickRunner == nullptr) {
            sysLogger->LogError("ZoneThread", "tick runner not initialized", {{"func", __func__}, {"zoneID", zoneID}});
            return false;
        }
        if (handler == nullptr) {
            sysLogger->LogError("ZoneThread", "handler not initialized", {{"func", __func__}, {"zoneID", zoneID}});
            return false;
        }
        if (perfCollector == nullptr) {
            sysLogger->LogError("ZoneThread", "perfCollector not initialized", {{"func", __func__}, {"zoneID", zoneID}});
            return false;
        }

        return true;
    }

    void ZoneThread::WorkerFunc() {
        auto lastTick = std::chrono::steady_clock::now();
        auto lastDeltaSnapshot = lastTick;
        auto lastFullSnapshot = lastTick;

        std::stringstream ss;
        ss << std::this_thread::get_id();
        sysLogger->LogInfo("ZoneThread", "zone thread started", {{"func", __func__}, {"threadID", ss.str()}});

        zone->InitializeMonster();
        while (running) {
            tickRunner->RunTick(workQueue, disconnects, 2000, [&] {
                const auto now = std::chrono::steady_clock::now();
                if (now - lastFullSnapshot >= FULL_SNAPSHOT_TICK) {
                    lastFullSnapshot = now;
                    lastDeltaSnapshot = now;
                    return ZoneState::TickSnapshot::Full;
                }
                if (now - lastDeltaSnapshot >= DELTA_SNAPSHOT_TICK) {
                    lastDeltaSnapshot = now;
                    return ZoneState::TickSnapshot::Delta;
                }
                return ZoneState::TickSnapshot::None;
            });

            const auto tickElapsed = std::chrono::steady_clock::now() - lastTick;
            const auto delay = tickElapsed - GAME_TICK;
            if (delay > std::chrono::milliseconds(50)) {
                sysLogger->LogWarn("ZoneThread", "tick delayed", {{"func", __func__}, {"zoneID", zoneID},
                    {"delay", std::chrono::duration_cast<std::chrono::milliseconds>(delay).count()}});
            }

            const auto sleepDur = GAME_TICK - tickElapsed;
            if (sleepDur > std::chrono::milliseconds(15))
                std::this_thread::sleep_for(sleepDur);

            lastTick += GAME_TICK; // 틱 지연 보정
        }
        // 남은 일반 이벤트는 버리고, Disconnect는 처리해 캐릭터를 저장한다.
        ZoneEvent event;
        while (workQueue.Dequeue(event)) {}
        ZoneDisconnectEvent disconnect;
        while (disconnects.pop(disconnect))
            handler->ProcessDisconnect(*zone, disconnect);
        handler->SaveRemainingCharacters(*zone);
    }

    void ZoneThread::Start() {
        if (running.exchange(true, std::memory_order_relaxed))
            return;

        try {
            thread = std::thread(&ZoneThread::WorkerFunc, this);
        }
        catch (...) {
            running.store(false, std::memory_order_relaxed);
            throw;
        }

        const DWORD_PTR mask = 1ull << ((zoneID - 1) * 2);
        if (SetThreadAffinityMask(thread.native_handle(), mask) == 0)
            sysLogger->LogError("ZoneThread", "Failed to set thread affinity", {{"func", __func__}, {"zoneID", zoneID}});
    }

    void ZoneThread::Stop() {
        if (!running.exchange(false, std::memory_order_relaxed))
            return;
        if (thread.joinable())
            thread.join();
        if (sysLogger)
            sysLogger->LogInfo("ZoneThread", "zone thread stopped", {{"func", __func__}, {"zoneID", zoneID}});
    }

    bool ZoneThread::CanEnqueue(const ZoneEvent& event) const {
        return perfCollector != nullptr &&
            (std::holds_alternative<ZonePacketEvent>(event) || running.load(std::memory_order_acquire));
    }

    bool ZoneThread::Enqueue(ZoneEvent& event) {
        if (!CanEnqueue(event))
            return false;
        const bool accepted = workQueue.Enqueue(event) != Base::EnqueueResult::Rejected;
        if (!accepted)
            perfCollector->AddZoneDropCnt(zoneID);
        return accepted;
    }

    bool ZoneThread::EnqueueDisconnect(ZoneDisconnectEvent event) {
        if (perfCollector == nullptr || !running.load(std::memory_order_acquire))
            return false;
        const bool accepted = disconnects.push(event);
        if (!accepted)
            perfCollector->AddZoneDropCnt(zoneID);
        return accepted;
    }

    bool ZoneThread::EnqueueDeferred(ZoneEvent& event) {
        if (!CanEnqueue(event))
            return false;
        const bool accepted = workQueue.EnqueueDeferred(event) != Base::EnqueueResult::Rejected;
        if (!accepted)
            perfCollector->AddZoneDropCnt(zoneID);
        return accepted;
    }
}

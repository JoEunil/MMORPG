module;

#include <cstdint>

module Core.NonSimulation.ThreadPool;
import <memory>;
import <thread>;
import <atomic>;
import <sstream>;

import Core.LoggerGlobal;
import Core.Interface.IPacketView;
import Base.Queue.BackPressurePolicy;

namespace Core {
    void NonSimulationThreadPool::Start() {
        m_running.store(true, std::memory_order_relaxed);

        m_threads.resize(NON_SIMULATION_THREADPOOL_SIZE);
        for (int i = 0; i < NON_SIMULATION_THREADPOOL_SIZE; i++)
        {
            m_threads[i] = std::thread(&NonSimulationThreadPool::WorkFunc, this);
        }
    }

    void NonSimulationThreadPool::Stop() {
        if (!m_running.exchange(false, std::memory_order_relaxed))
            return;
        m_eventQueue.Stop();

        for (auto& t : m_threads)
        {
            if (t.joinable())
                t.join();
        }
        sysLogger->LogInfo("NonSimulationThreadPool", "non zone thread stopped", {{"func", __func__}});
    }

    void NonSimulationThreadPool::WorkFunc() {
        auto tid = std::this_thread::get_id();
        std::stringstream ss;
        ss << tid;
        sysLogger->LogInfo("NonSimulationThreadPool", "non zone thread started", {{"func", __func__}, {"threadID", ss.str()}});
        NonSimulationEvent event;
        while (m_eventQueue.Dequeue(event))
        {
            dispatcher.Process(event);
        }
        sysLogger->LogInfo("NonSimulationThreadPool", "non zone worker stopped", {{"func", __func__}, {"threadID", ss.str()}});
    }

    void NonSimulationThreadPool::EnqueuePacket(std::unique_ptr<IPacketView, PacketViewDeleter> packet) {
        if (!m_running.load(std::memory_order_relaxed))
            return;

        NonSimulationEvent event = NonSimulationWorkEvent{std::move(packet)};
        if (m_eventQueue.Enqueue(std::move(event), Base::Priority::Droppable) == Base::EnqueueResult::Rejected)
            errorLogger->LogWarn("NonSimulationThreadPool", "work queue full", {{"func", __func__}});
    }

    void NonSimulationThreadPool::EnqueueLobbyReturn(const std::shared_ptr<ZoneTransfer>& transfer) {
        // 종료 중이면 남은 전환은 SessionManager::Shutdown이 넘겨주고 Initializer::FinishShutdown이 저장한다.
        if (!m_running.load(std::memory_order_relaxed))
            return;

        NonSimulationEvent event = NonSimulationLobbyReturnEvent{transfer};
        if (m_eventQueue.Enqueue(std::move(event), Base::Priority::Important) == Base::EnqueueResult::Rejected) {
            errorLogger->LogWarn("NonSimulationThreadPool", "lobby return queue overflow", {{"func", __func__}});
            dispatcher.Process(event);
        }
    }

    void NonSimulationThreadPool::EnqueueDisconnect(uint64_t sessionID) {
        if (!m_running.load(std::memory_order_relaxed))
            return;

        NonSimulationEvent event = NonSimulationDisconnectEvent{sessionID};
        if (m_eventQueue.Enqueue(std::move(event), Base::Priority::Important) == Base::EnqueueResult::Rejected) {
            errorLogger->LogError("NonSimulationThreadPool", "disconnect queue overflow", {{"func", __func__}, {"session", sessionID}});
            dispatcher.Process(event);
        }
    }
}

module;
#include <type_traits>
#include <variant>
#include <cstdint>
#include <mutex>
#include <thread>
#include <atomic>
#include <chrono>
#include <sstream>

module Core.NonSimulation.ChatThreadPool;

namespace Core {
    uint64_t ChatThreadPool::OnSessionEnteredWorld(uint64_t sessionID, uint16_t zoneID, uint32_t profileID) {
        const auto chatID = AddChatSession(sessionID, profileID);
        EnqueueZoneJoin(sessionID, zoneID);
        return chatID;
    }

    void ChatThreadPool::OnSessionZoneChanged(uint64_t sessionID, uint16_t previousZoneID, uint16_t currentZoneID) {
        if (currentZoneID != 0)
            EnqueueZoneJoin(sessionID, currentZoneID);
        else if (previousZoneID != 0)
            EnqueueZoneLeave(sessionID, previousZoneID);
    }

    void ChatThreadPool::OnSessionClosed(uint64_t sessionID, uint16_t zoneID) {
        if (zoneID != 0)
            EnqueueZoneLeave(sessionID, zoneID);
        DeleteChatSession(sessionID);
    }

    namespace {
        constexpr auto CHAT_BATCH_WINDOW = std::chrono::milliseconds(15);
        constexpr int CHAT_BATCH_SIZE = 100;
    }

    void ChatThreadPool::ThreadFunc() {
        auto tid = std::this_thread::get_id();
        std::stringstream ss;
        ss << tid;
        sysLogger->LogInfo("ChatThreadPool", "chat thread started", {{"func", __func__}, {"threadID", ss.str()}});
        while (m_running.load(std::memory_order_relaxed)) {
            int processed = 0;
            for (; processed < CHAT_BATCH_SIZE; ++processed) {
                if (!ProcessQueuedEvent())
                    break;
            }

            m_handler.FlushChatBatches();

            // Batch가 가득 찬 동안은 sleep 없이 다음 batch를 즉시 처리한다.
            if (processed == CHAT_BATCH_SIZE)
                continue;

            std::this_thread::sleep_for(CHAT_BATCH_WINDOW);
        }
    }

    bool ChatThreadPool::ProcessQueuedEvent() {
        if (!m_running.load(std::memory_order_relaxed))
            return false;

        ChatEvent curr;
        if (!m_chatQueue.Dequeue(curr))
            return false;

        if (!m_running.load(std::memory_order_relaxed))
            return false;

        std::visit([this](const auto& event) {
            using Event = std::decay_t<decltype(event)>;
            if constexpr (std::is_same_v<Event, ChatZoneJoinEvent> || std::is_same_v<Event, ChatZoneLeaveEvent>)
                ProcessZoneTransition(event);
            else
                m_handler.Process(event);
        }, curr);
        return true;
    }

    template<typename ZoneEvent>
    void ChatThreadPool::ProcessZoneTransition(const ZoneEvent& event) {
        std::lock_guard<std::mutex> lock(m_zoneSequenceMutex);
        auto sequenceIt = m_currentZoneSequence.find(event.senderSessionID);
        if (sequenceIt == m_currentZoneSequence.end()) {
            errorLogger->LogError("ChatThreadPool", "zone transition before session add", {{"func", __func__}, {"session", event.senderSessionID}, {"sequence", event.zoneSequence}});
            return;
        }

        if (event.zoneSequence != sequenceIt->second) {
            return;
        }

        m_handler.Process(event);
    }

}

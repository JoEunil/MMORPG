module;
#include <cstddef>

export module Core.Chat;
import <mutex>;
import <thread>;
import <atomic>;
import <new>;
import <unordered_map>;
import <vector>;
import Base.Queue.NonBlockingBackPressure;

import Core.Chat.Event;
import Core.LoggerGlobal;
export import :EventHandler;
import Core.Config;
import Core.NonSimulation.Config;
import Core.Chat.ISessionLifecycleListener;
import Core.Interface.INetworkSender;
import Core.Packet.Writer;
import Core.PerfCollector;
import Base.Queue.BackPressurePolicy;

export import :SessionManager;

export namespace Core {
    // 제약: 1보다 크게 하려면 ChatDestKey 단위로 이벤트를 샤딩해야 한다.
    //       Zone 단위로만 나누면 Global 채팅을 모든 워커가 처리해야 한다.
    const uint16_t CHAT_WORKER_SIZE = 1;

    class ChatThreadPool : public ISessionLifecycleListener {
        ChatEventHandler m_handler;
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> m_chatIdGenerater{1};
        char padding[std::hardware_destructive_interference_size - sizeof(uint64_t)];

        Base::NonBlockingBackPressureQueue<ChatEvent, CHAT_QUEUE_SIZE, CHAT_DEFER_QUEUE_SIZE> m_chatQueue;

        // 제약: NonBlockingBackPressureQueue는 기본 큐와 지연 큐를 합친 순서를 보장하지 않는다.
        //       세션별 최신 Zone 전환 sequence를 두고, 그보다 오래된 전환 이벤트는 버린다.
        std::mutex m_zoneSequenceMutex;
        std::unordered_map<uint64_t, uint64_t> m_currentZoneSequence;

        std::vector<std::thread> m_workerThreadPool;
        std::atomic<bool> m_running = false;

      public:
        ChatThreadPool(INetworkSender& sender, PacketWriter& writer, CorePerfCollector& perfCollector)
            : m_handler(sender, writer, perfCollector) {
            m_currentZoneSequence.reserve(MAX_USER_CAPACITY);
        }

        ~ChatThreadPool() override { Stop(); }

        void Start() {
            m_running.store(true, std::memory_order_relaxed);
            for (int i = 0; i < CHAT_WORKER_SIZE; i++) {
                m_workerThreadPool.emplace_back(&ChatThreadPool::ThreadFunc, this);
            }
        }

        void Stop() {
            if (!m_running.exchange(false, std::memory_order_relaxed))
                return;
            for (auto& t : m_workerThreadPool) {
                if (t.joinable())
                    t.join();
            }
        }

      private:
        void ThreadFunc();
        bool ProcessQueuedEvent();
        template<typename ZoneEvent>
        void ProcessZoneTransition(const ZoneEvent& event);

        uint64_t OnSessionEnteredWorld(uint64_t sessionID, uint16_t zoneID, uint32_t profileID) override;
        void OnSessionZoneChanged(uint64_t sessionID, uint16_t previousZoneID, uint16_t currentZoneID) override;
        void OnSessionClosed(uint64_t sessionID, uint16_t zoneID) override;

        uint64_t AddChatSession(uint64_t session, uint32_t profileId) {
            uint64_t chatID = m_chatIdGenerater.fetch_add(1, std::memory_order_relaxed);

            {
                std::lock_guard<std::mutex> lock(m_zoneSequenceMutex);
                m_currentZoneSequence.insert_or_assign(session, 1);
            }

            ChatEvent e = ChatSessionAddEvent{.senderSessionID = session, .senderChatID = chatID, .senderProfileId = profileId};
            EnqueueChat(e);
            return chatID;
        }

        void DeleteChatSession(uint64_t session) {
            ChatEvent e = ChatSessionDeleteEvent{.senderSessionID = session};
            EnqueueChat(e);
        }

      public:
        bool EnqueueChat(ChatEvent& event, Base::Priority priority = Base::Priority::Droppable) {
            if (!m_running.load(std::memory_order_relaxed))
                return false;

            return m_chatQueue.Enqueue(event, priority) != Base::EnqueueResult::Rejected;
        }

      private:
        template<typename ZoneEvent>
        void EnqueueZoneTransition(ZoneEvent& event) {
            const uint64_t session = event.senderSessionID;
            const uint64_t zoneID = event.zoneID;

            std::lock_guard<std::mutex> lock(m_zoneSequenceMutex);
            auto it = m_currentZoneSequence.find(session);
            if (it == m_currentZoneSequence.end()) {
                errorLogger->LogError("ChatThreadPool", "zone transition before session add", {{"func", __func__}, {"session", session}, {"zoneID", zoneID}});
                return;
            }

            event.zoneSequence = it->second + 1;

            ChatEvent queued = event;
            if (EnqueueChat(queued, Base::Priority::Important)) {
                it->second = event.zoneSequence;
                return;
            }

            errorLogger->LogError("ChatThreadPool", "zone transition queue overflow", {{"func", __func__}, {"session", session}, {"zoneID", zoneID}});
        }

        void EnqueueZoneJoin(uint64_t session, uint16_t dest) {
            ChatZoneJoinEvent e{.senderSessionID = session, .zoneID = dest};
            EnqueueZoneTransition(e);
        }

        void EnqueueZoneLeave(uint64_t session, uint16_t zoneID) {
            ChatZoneLeaveEvent e{.senderSessionID = session, .zoneID = zoneID};
            EnqueueZoneTransition(e);
        }
    };
}

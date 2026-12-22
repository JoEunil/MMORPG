module;

#include <cstdint>

export module Net.ClientContext.SendQueue;
import <mutex>;
import <utility>;
import <vector>;
import Base.Queue.Ring;
import Net.Config;
import Net.IOCP.Overlapped;

export namespace Net
{
    enum class EnqueueSendResult
    {
        Ready,      // 큐에 적재됨. 호출자가 송신 담당이 되어 TakeBatch로 큐를 비운다
        Queued,     // 큐에 적재됨. 현재 송신 담당이 순서대로 보낸다
        QueueFull,
        Failed
    };
    // 정책: 큐는 세션 ID가 맞을 때만 Lock으로 열린다. 컨텍스트가 재사용되면 이전 세션의 송신과 완료 처리는 Lock에서 걸러진다.
    // 정책: 큐에는 송신 요청만 담고, Overlapped는 WSASend를 걸 때 받는다. 그래서 Overlapped 수는 진행 중인 송신 수와 같다.
    // 동기화: 큐 상태는 세션별 m_mutex로 보호하고, Access가 락을 쥐고 있는 동안에만 바꾼다. 다른 세션과는 락을 공유하지 않는다.
    class SendQueue {
    public:
        class Access {
        public:
            Access() = default;
            Access(std::unique_lock<std::mutex> lock, SendQueue& queue) : m_lock(std::move(lock)), m_queue(&queue) {}
            explicit operator bool() const { return m_queue != nullptr; }

            EnqueueSendResult Enqueue(SendItem&& item) {
                if (m_queue->m_closing)
                    return EnqueueSendResult::Failed;
                if (!m_queue->m_sendQueue.push(std::move(item)))
                    return EnqueueSendResult::QueueFull;
                return m_queue->ClaimPosting() ? EnqueueSendResult::Ready : EnqueueSendResult::Queued;
            }

            // 쌓인 요청을 MAX_SEND_BATCH개까지 꺼내 WSASend 한 번에 보낼 묶음으로 만든다.
            // 꺼낼 수 없으면 송신 담당을 내려놓고 false를 돌려준다.
            bool TakeBatch(std::vector<SendItem>& out, bool& closeReady) {
                if (m_queue->m_inFlight >= MAX_IN_FLIGHT_SENDS || m_queue->m_sendQueue.empty()) {
                    m_queue->m_posting = false;
                    closeReady = m_queue->TakeCloseLocked();
                    return false;
                }
                SendItem item;
                while (out.size() < MAX_SEND_BATCH && m_queue->m_sendQueue.pop(item))
                    out.push_back(std::move(item));
                ++m_queue->m_inFlight;
                return true;
            }

            // 보낼 Overlapped를 얻지 못했을 때 송신 담당을 내려놓는다.
            // 진행 중인 송신이 없으면 다시 깨울 완료 통지가 없으므로 false를 돌려준다.
            bool ReleasePosting() {
                m_queue->m_posting = false;
                return m_queue->m_inFlight > 0;
            }

            bool Complete(bool& closeReady) {
                if (m_queue->m_inFlight > 0)
                    --m_queue->m_inFlight;
                if (m_queue->ClaimPosting())
                    return true;
                closeReady = m_queue->TakeCloseLocked();
                return false;
            }

            bool RequestClose() {
                m_queue->m_closing = true;
                return m_queue->TakeCloseLocked();
            }

        private:
            std::unique_lock<std::mutex> m_lock;
            SendQueue* m_queue = nullptr;
        };

        Access Lock(uint64_t expectedSessionID) {
            std::unique_lock<std::mutex> lock(m_mutex);
            if (m_sessionID == 0 || m_sessionID != expectedSessionID)
                return {};
            return {std::move(lock), *this};
        }

        void Open(uint64_t sessionID) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_sessionID = sessionID;
        }

        void Clear() {
            std::lock_guard<std::mutex> lock(m_mutex);
            SendItem pending;
            while (m_sendQueue.pop(pending))
                pending = SendItem{};
            m_sessionID = 0;
            m_inFlight = 0;
            m_posting = false;
            m_closing = false;
            m_closeTaken = false;
        }

    private:
        Base::RingQueue<SendItem, SEND_QUEUE_SIZE> m_sendQueue;
        std::mutex m_mutex;
        uint64_t m_sessionID = 0; // 0이면 사용하는 세션 없음
        uint8_t m_inFlight = 0;
        bool m_posting = false;
        bool m_closing = false;
        bool m_closeTaken = false;

        bool ClaimPosting() {
            if (m_posting || m_inFlight >= MAX_IN_FLIGHT_SENDS || m_sendQueue.empty())
                return false;
            m_posting = true;
            return true;
        }

        bool TakeCloseLocked() {
            if (!m_closing || m_closeTaken || m_posting || m_inFlight > 0 || !m_sendQueue.empty())
                return false;
            m_closeTaken = true;
            return true;
        }
    };
}

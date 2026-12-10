module;


export module Net.ClientContext.SendQueue;
import <mutex>;
import <optional>;
import Base.Queue.Ring;
import Net.Config;
import Net.IOCP.Overlapped.Pool;
import Net.IOCP.Overlapped;

export namespace Net
{
    enum class EnqueueSendResult
    {
        Ready,      // 큐에 적재됨. 호출자가 송신 담당이 되어 TakeNext로 큐를 비운다
        Queued,     // 큐에 적재됨. 현재 송신 담당이 순서대로 보낸다
        QueueFull,   // 큐 가득참
        Failed     // 실패
    };
    class SendQueue {
        Base::RingQueue<STOverlappedEx*, SEND_QUEUE_SIZE> m_sendQueue;
        std::mutex m_mutex;
        uint8_t m_inFlight = 0;
        bool m_posting = false;

        bool ClaimPosting() {
            if (m_posting || m_inFlight >= MAX_IN_FLIGHT_SENDS || m_sendQueue.empty())
                return false;
            m_posting = true;
            return true;
        }

    public:
        EnqueueSendResult Enqueue(STOverlappedEx* work) {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (!m_sendQueue.push(work))
                return EnqueueSendResult::QueueFull;
            return ClaimPosting() ? EnqueueSendResult::Ready : EnqueueSendResult::Queued;
        }

        std::optional<STOverlappedEx*> TakeNext() {
            std::lock_guard<std::mutex> lock(m_mutex);
            STOverlappedEx* res = nullptr;
            if (m_inFlight < MAX_IN_FLIGHT_SENDS && m_sendQueue.pop(res)) {
                ++m_inFlight;
                return res;
            }
            m_posting = false;
            return std::nullopt;
        }

        bool Complete() {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_inFlight > 0)
                --m_inFlight;
            return ClaimPosting();
        }

        void Clear(OverlappedExPool* overlappedExPool) {
            std::lock_guard<std::mutex> lock(m_mutex);
            STOverlappedEx* pending = nullptr;
            while (m_sendQueue.pop(pending))
                overlappedExPool->Return(pending);
            m_inFlight = 0;
            m_posting = false;
        }
    };
}

module;

#include <cstddef>
#include <cstdint>

export module Net.ClientContext;
import <mutex>;
import <new>;
import <optional>;
import <algorithm>;
import <atomic>;
import <memory>;
import <span>;
import <utility>;
import <vector>;
import Net.Initializer;
import Net.ClientContext.RingBuffer;
import Net.ClientContext.PacketView;
import Net.Session.IPongReceiver;
import Net.ClientContext.IReceiveContext;
import Net.IOCP.Overlapped.Pool;
import Net.ClientContext.Jitter;
import Net.ClientContext.AccumulatedBuffer;
import Net.ClientContext.SendQueue;
import Net.Config;
import Base.FixedObjectPool;
import Core.LoggerGlobal;

export namespace Net {
    inline const uint16_t EMPTY_SLOT = RING_BUFFER_SIZE;
    inline const std::pair<uint16_t, uint16_t> EMPTY_PAIR{ EMPTY_SLOT, EMPTY_SLOT };
    // 정책: 수신 데이터는 복사 없이 PacketView로 넘기고, 반납된 구간은 seq 순서로 모아 링버퍼에 돌려준다.
    // 정책: 연결이 끊기고 PacketView가 모두 반납된 뒤 종료를 정확히 한 번 통지한다. 통지가 끝나야 재사용할 수 있다.
    // 동기화: 상태 변경은 m_mutex 아래에서 한다. 잠금 순서는 SessionManager shard 락 → m_mutex다.
    // 동기화: m_mutex가 recursive인 이유는, 디스패치가 실패해 PacketView가 즉시 반납되면 같은 스레드가 ReleaseBuffer에서 다시 잠그기 때문이다.
    class ClientContext : public IBufferRelease, public IReceiveContext {
        uint32_t m_seq = 0;

        RingBuffer m_buffer{ RING_BUFFER_SIZE };
        AccumulatedBuffer m_accumulatedBuf;
        uint64_t m_sessionID = 0;

        Jitter m_jitter{};

        std::atomic<bool> m_connected = false;
        std::atomic<bool> m_gameSession = false;
        enum class DisconnectNotification : uint8_t { Waiting, Sending, Done };
        std::atomic<DisconnectNotification> m_disconnectNotification = DisconnectNotification::Waiting;
        // 서로 다른 실행 경로에서 갱신되는 작업 카운터 간 false sharing 방지.
        alignas(std::hardware_destructive_interference_size) std::atomic<int16_t> m_workingCnt = 0; // buffer 조각(패킷)을 점유하고 있는 작업의 수
        alignas(std::hardware_destructive_interference_size) std::atomic<int16_t> m_pendingIOCnt = 0; // Context 내부 버퍼를 참조하는 pending RECV 수
        char padding[std::hardware_destructive_interference_size - sizeof(std::atomic<int16_t>)];

        mutable std::recursive_mutex m_mutex;
        uint16_t m_releaseIdx = 0;
        std::vector<std::pair<uint16_t, uint16_t>> m_releaseQ;
        // sequence % RELEASE_Q_SIZE를 index로 사용해서 ring Queue로 사용

		SendQueue m_sendQueue;

        inline static OverlappedExPool* overlappedExPool;
        inline static IPongReceiver* pongReceiver;
        inline static Base::FixedObjectPool<PacketView, PACKETVIEWPOOL_SIZE> packetViewPool;

        void BuildPacketViewLocked(PacketView* packet, uint32_t packetLen, uint8_t opcode);
        bool DequeueRecvQLocked(std::optional<uint64_t>& pongRTT);
        bool IsValidEnqueueLocked(uint64_t expectedSessionID, std::byte* ptr, size_t len);
        void EnqueueReleaseQ(PacketBufferInfo info);
        void TryNotifyDisconnectLocked();

        static void Initialize(OverlappedExPool* o, IPongReceiver* p) {
            overlappedExPool = o;
            pongReceiver = p;
        }
        static bool IsReady() {
            if (overlappedExPool == nullptr) {
                Core::errorLogger->LogError("ClientContext", "overlappedPool not Initialized", {{"func", __func__}});
                return false;
            }
            if (pongReceiver == nullptr) {
                Core::errorLogger->LogError("ClientContext", "pongReceiver not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;
    public:
        ClientContext() : m_accumulatedBuf(m_buffer.GetStartPtr()){
            m_releaseQ.resize(RELEASE_Q_SIZE, { EMPTY_SLOT, EMPTY_SLOT });
        }


        std::span<std::byte> BeginRecvIO(uint64_t expectedSessionID) override;
        void CompleteRecvIO(uint64_t expectedSessionID) override;
        bool IsSessionAlive(uint64_t expectedSessionID) const override {
            return m_connected.load(std::memory_order_acquire) && m_sessionID == expectedSessionID;
        }
        bool CanRecycle() const {
            // 마지막 PacketView 반납/종료 통지 스택이 완전히 빠져나오기 전에는
            // 재사용하지 않는다. pool mutex 아래에서 기다리지 않고 다음 flush로 넘긴다.
            std::unique_lock<std::recursive_mutex> lock(m_mutex, std::try_to_lock);
            if (!lock.owns_lock())
                return false;
            return !m_connected.load(std::memory_order_acquire)
                and m_disconnectNotification.load(std::memory_order_acquire) == DisconnectNotification::Done
                and m_workingCnt.load(std::memory_order_acquire) == 0
                and m_pendingIOCnt.load(std::memory_order_acquire) == 0;
        }

        void InitSession(uint64_t session) {
            {
                std::lock_guard<std::recursive_mutex> lock(m_mutex);
                m_sessionID = session;
                m_buffer.Clear();
                m_seq = 0;
                m_releaseIdx = 0;
                std::fill(m_releaseQ.begin(), m_releaseQ.end(), EMPTY_PAIR);
                m_disconnectNotification.store(DisconnectNotification::Waiting, std::memory_order_release);
                m_connected.store(true, std::memory_order_seq_cst);
                m_workingCnt.store(0, std::memory_order_seq_cst);
                m_pendingIOCnt.store(0, std::memory_order_seq_cst);
                m_gameSession.store(true, std::memory_order_release);
                m_jitter = Jitter{};
                m_accumulatedBuf.Clear();
            }
            m_sendQueue.Clear(overlappedExPool);
        }
        void Disconnect() {
            std::lock_guard<std::recursive_mutex> lock(m_mutex);
            bool wasConnected = m_connected.exchange(false, std::memory_order_seq_cst);
            if (wasConnected)
                TryNotifyDisconnectLocked();
        }
        bool CheckGameSession() const override {
            return m_gameSession.load(std::memory_order_acquire);
        }

        void ReleaseBuffer(PacketView* pv) override;
        bool EnqueueRecvQ(uint64_t expectedSessionID, std::byte* ptr, size_t len) override;

        SendQueue& GetSendQueue() { return m_sendQueue; }
    };
}

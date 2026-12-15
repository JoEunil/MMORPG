module;

#include <cstddef>

module Net.ClientContext;
import <mutex>;
import <optional>;
import <utility>;
import <memory>;
import Net.PacketFilter;
import Net.Config;
import Net.ClientContext.PacketView;
import Core.Interface.IPacketView;
import Core.LoggerGlobal;

namespace Net {
    void ClientContext::BuildPacketViewLocked(PacketView* packet, uint32_t packetLen, uint8_t opcode) {
        packet->Clear();
        packet->SetBufferInfo(PacketBufferInfo{.seq = m_seq++, .front = m_accumulatedBuf.GetFront(), .rear = static_cast<uint16_t>((m_accumulatedBuf.GetFront() + packetLen - 1) & RING_BUFFER_SIZE_MASK)}, m_buffer.GetStartPtr());
        packet->SetSessionId(m_sessionID);
        packet->SetOpcode(opcode);
        packet->SetOwner(this);
    }
    bool ClientContext::DequeueRecvQLocked(std::optional<uint64_t>& pongRTT) {
        PacketHeader header;
        PacketValidation valid = NetPacketFilter::HasCompletePacket(m_accumulatedBuf, header, m_sessionID);
        if (valid == PacketValidation::Incomplete) {
            return false;
        }
        if (valid == PacketValidation::Invalid) {
			m_gameSession.store(false, std::memory_order_release);
            return false;
        }

        PacketView* packet = packetViewPool.Allocate();
        if (!packet) {
            Core::errorLogger->LogWarn("ClientContext", "packetViewPool empty", {{"func", __func__}});
            m_gameSession.store(false, std::memory_order_release);
            return false;
        }

        BuildPacketViewLocked(packet, header.length, header.opcode);
        std::unique_ptr<Core::IPacketView, Core::PacketViewDeleter> pv(static_cast<Core::IPacketView*>(packet), Core::PacketViewDeleter{});

        m_accumulatedBuf.Pop(header.length);
        m_workingCnt.fetch_add(1, std::memory_order_seq_cst);

        if (!NetPacketFilter::TryDispatch(std::move(pv), m_jitter, pongRTT)) {
            m_gameSession.store(false, std::memory_order_release);
            return false;
        }
        return true;
    }
    uint16_t ClientContext::BeginRecvIO(uint64_t expectedSessionID, std::byte*& buffer) {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        if (!m_connected.load(std::memory_order_seq_cst) || m_sessionID != expectedSessionID) {
            buffer = nullptr;
            return 0;
        }

        BufferFragment temp;
        uint16_t len = m_buffer.TryAcquireBuffer(temp, RECV_BUFFER_SIZE);
        buffer = temp.startPtr;
        if (len == 0) {
            Core::errorLogger->LogError("ClientContext", "can't allocate pending recv buffer", {{"func", __func__}, {"sessionID", m_sessionID}, {"front", m_accumulatedBuf.GetFront()}, {"rear", m_accumulatedBuf.GetRear()}});
            return 0;
        }

        m_pendingIOCnt.fetch_add(1, std::memory_order_seq_cst);
        return len;
    }

    void ClientContext::CompleteRecvIO(uint64_t expectedSessionID) {
        if (m_sessionID != expectedSessionID) {
            Core::errorLogger->LogError("ClientContext", "pending IO session mismatch", {{"func", __func__}, {"expected", expectedSessionID}, {"actual", m_sessionID}});
            return;
        }

        int16_t previous = m_pendingIOCnt.fetch_sub(1, std::memory_order_seq_cst);
        if (previous <= 0) {
            m_pendingIOCnt.fetch_add(1, std::memory_order_seq_cst);
            Core::errorLogger->LogError("ClientContext", "pending IO counter underflow", {{"func", __func__}, {"sessionID", expectedSessionID}, {"previous", previous}});
            return;
        }
    }

    bool ClientContext::IsValidEnqueueLocked(uint64_t expectedSessionID, std::byte* ptr, size_t len) {
        if (!m_connected.load(std::memory_order_seq_cst) or m_sessionID != expectedSessionID)
            return false;
        if (!m_gameSession.load(std::memory_order_acquire) or len == 0 or len > RECV_BUFFER_SIZE)
            return false;
        if (!m_accumulatedBuf.IsNextPos(ptr))
            return false;
        return true;
    }

    bool ClientContext::EnqueueRecvQ(uint64_t expectedSessionID, std::byte* ptr, size_t len) {
        std::unique_lock<std::recursive_mutex> lock(m_mutex);
        if (!IsValidEnqueueLocked(expectedSessionID, ptr, len))
            return false;

        uint16_t rear = m_accumulatedBuf.Push(static_cast<uint32_t>(len));
        m_buffer.ReleaseLeftOver(rear + 1, len != 0);

        std::optional<uint64_t> pongRTT;
        while (DequeueRecvQLocked(pongRTT)) {}
        bool valid = m_gameSession.load(std::memory_order_acquire);
        lock.unlock();
        // Disconnect/BeginRecvIO는 shard -> Context 순서다. 수신 경로는
        // Context lock을 풀고 shard를 얻어 역순 잠금을 만들지 않는다.
        // 이 호출의 pending RECV 참조가 반환될 때까지 Context 재사용은 금지된다.
        if (pongRTT)
            pongReceiver->PongReceived(expectedSessionID, *pongRTT);
        return valid;
    }

    void ClientContext::EnqueueReleaseQ(PacketBufferInfo info) {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        m_releaseQ[info.seq & RELEASE_Q_SIZE_MASK] = std::make_pair(info.front, info.rear);
        auto current = m_releaseQ[m_releaseIdx];
        while (current != EMPTY_PAIR and m_buffer.Release(current.first, current.second))
        {
            m_releaseQ[m_releaseIdx] = std::make_pair(EMPTY_SLOT, EMPTY_SLOT);
            m_releaseIdx++;
            m_releaseIdx &= RELEASE_Q_SIZE_MASK;
            current = m_releaseQ[m_releaseIdx];
        }
    }

    void ClientContext::ReleaseBuffer(PacketView* pv) {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        if (m_connected.load(std::memory_order_seq_cst))
            EnqueueReleaseQ(pv->GetBufferInfo());
        int16_t previous = m_workingCnt.fetch_sub(1, std::memory_order_seq_cst);
        pv->Clear();
        packetViewPool.Deallocate(pv);
        if (previous == 1)
            TryNotifyDisconnectLocked();
    }

    void ClientContext::TryNotifyDisconnectLocked() {
        if (m_connected.load(std::memory_order_seq_cst) || m_workingCnt.load(std::memory_order_seq_cst) != 0)
            return;
        auto expected = DisconnectNotification::Waiting;
        if (!m_disconnectNotification.compare_exchange_strong(expected, DisconnectNotification::Sending,
            std::memory_order_acq_rel))
            return;
        // 마지막 PacketView가 workingCnt를 0으로 만든 뒤에도 종료 통지 완료 전에는
        // pool이 Clear로 새 session ID를 덮어쓰지 못하게 한다. 통지는 정확히 한 번이다.
        NetPacketFilter::Disconnect(m_sessionID);
        m_disconnectNotification.store(DisconnectNotification::Done, std::memory_order_release);
    }
}

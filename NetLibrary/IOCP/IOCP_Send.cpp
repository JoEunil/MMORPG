module;

#include <winsock2.h>
#include <windows.h>
#include <mswsock.h>

module Net.IOCP;
import <utility>;
import <memory>;
import <optional>;
import <string>;
import <vector>;
import Net.IOCP.Overlapped.Pool;
import Net.Session;
import Net.Session.Socket;
import Net.ClientContext;
import Net.ClientContext.SendQueue;
import Core.Interface.IPacket;

namespace Net {
    void IOCP::HandleSendCompletion(STOverlappedEx* work, DWORD bytesTransferred) {
        const SOCKET sock = work->clientSocket;
        const uint64_t sessionID = work->sessionID;
        if (static_cast<int>(bytesTransferred) < work->totalBytes) {
            Core::errorLogger->LogWarn("IOCP", "partial send completion, disconnect", {{"func", __func__}, {"session", sessionID},
                {"sent", bytesTransferred}, {"total", work->totalBytes}});
            overlappedExPool.Return(work);
            CleanUpSocket(sock, sessionID);
            return;
        }
        overlappedExPool.Return(work);
        bool posting = false;
        bool closeReady = false;
        {
            SendQueue::Access target = sessionManager.GetSendQueue(sock, sessionID);
            if (target)
                posting = target.Complete(closeReady);
        }
        if (posting)
            DrainSendQueue(sock, sessionID);
        else if (closeReady)
            CleanUpSocket(sock, sessionID);
    }

    void IOCP::DrainSendQueue(SOCKET sock, uint64_t sessionID) {
        const std::optional<SessionRef> session = sessionManager.FindSession(sock, sessionID);
        if (!session)
            return;
        while (true) {
            STOverlappedEx* work = overlappedExPool.Acquire();
            bool taken = false;
            bool closeReady = false;
            bool stalled = false;
            {
                SendQueue::Access queue = session->context.LockSendQueue(sessionID);
                if (!queue) {
                    if (work)
                        overlappedExPool.Return(work);
                    return;
                }
                if (work)
                    taken = queue.TakeBatch(work->sendItems, closeReady);
                else
                    stalled = !queue.ReleasePosting();
            }
            if (!work) {
                // 정책: 진행 중인 송신이 없는데 Overlapped도 없으면 큐를 다시 비울 계기가 없으므로 연결을 끊는다.
                if (stalled) {
                    Core::errorLogger->LogError("IOCP", "send overlapped pool exhausted, disconnect", {{"func", __func__}, {"session", sessionID}});
                    CleanUpSocket(sock, sessionID);
                }
                return;
            }
            if (!taken) {
                overlappedExPool.Return(work);
                if (closeReady)
                    CleanUpSocket(sock, sessionID);
                return;
            }
            work->op = IOOperation::SEND;
            work->clientSocket = sock;
            work->sessionID = sessionID;
            for (const auto& item : work->sendItems)
                item.AppendBuffers(work->wsaBuf);
            // 제약: 송신 담당은 m_posting으로 세션마다 하나뿐이라, 큐 락을 푼 뒤 WSASend를 걸어도 송신 순서가 섞이지 않는다.
            const SocketPostResult result = BeginSend(session->socket, work);
            if (result == SocketPostResult::Posted)
                continue;
            if (result == SocketPostResult::Failed)
                CleanUpSocket(sock, sessionID);
            return;
        }
    }

    void IOCP::CloseAfterSend(uint64_t sessionID) {
        const SOCKET sock = sessionManager.GetSocket(sessionID);
        if (sock == INVALID_SOCKET)
            return;
        bool closeNow = false;
        {
            SendQueue::Access target = sessionManager.GetSendQueue(sock, sessionID);
            if (!target)
                return;
            closeNow = target.RequestClose();
        }
        if (closeNow)
            CleanUpSocket(sock, sessionID);
    }

    void IOCP::PostSend(SendItem item, uint64_t sessionID, bool disconnectOnFull) {
        if (!m_isRunning.load(std::memory_order_relaxed))
            return;
        const SOCKET sock = sessionManager.GetSocket(sessionID);
        if (sock == INVALID_SOCKET)
            return;
        EnqueueSendResult status = EnqueueSendResult::Failed;
        {
            SendQueue::Access target = sessionManager.GetSendQueue(sock, sessionID);
            if (target)
                status = target.Enqueue(std::move(item));
        }
        if (status == EnqueueSendResult::Ready)
            DrainSendQueue(sock, sessionID);
        else if (status == EnqueueSendResult::QueueFull) {
            if (disconnectOnFull) {
                Core::errorLogger->LogWarn("IOCP", "send queue full, disconnect", {{"func", __func__}, {"session", sessionID}});
                CleanUpSocket(sock, sessionID);
            }
            else
                Core::errorLogger->LogWarn("IOCP", "send queue full, packet dropped", {{"func", __func__}, {"session", sessionID}});
        }
    }

    void IOCP::SendData(uint64_t sessionID, std::shared_ptr<Core::IPacket> packet)
    {
        if (packet)
            PostSend(SendItem{.shared = std::move(packet)}, sessionID, false);
    }

    void IOCP::SendDataChunks(uint64_t sessionID, std::shared_ptr<Core::IPacket> header, std::shared_ptr<const Core::PacketChunks> chunks)
    {
        if (header)
            PostSend(SendItem{.shared = std::move(header), .chunks = std::move(chunks)}, sessionID, false);
    }

    void IOCP::SendDataUnique(uint64_t sessionID, std::unique_ptr<Core::IPacket, Core::PacketDeleter> packet)
    {
        // 정책: 단일 대상 응답은 클라이언트 상태를 바꾸므로 버리지 않는다. 큐에 넣지 못하면 연결을 끊는다.
        if (packet)
            PostSend(SendItem{.unique = std::move(packet)}, sessionID, true);
    }

    SocketPostResult IOCP::BeginSend(SessionSocket& socket, STOverlappedEx* pOverlappedEx) {
        pOverlappedEx->ClearOverlapped();
        pOverlappedEx->totalBytes = 0;
        for (auto& buf : pOverlappedEx->wsaBuf)
            pOverlappedEx->totalBytes += buf.len;
        m_pendingIO.fetch_add(1);
        const SocketPostResult result = socket.Send(pOverlappedEx->sessionID, *pOverlappedEx);
        if (result != SocketPostResult::Posted) {
            overlappedExPool.Return(pOverlappedEx);
            CompleteIO();
        }
        return result;
    }

}

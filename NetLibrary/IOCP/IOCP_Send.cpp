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
            bool closeReady = false;
            std::optional<STOverlappedEx*> next;
            {
                SendQueue::Access queue = session->context.LockSendQueue(sessionID);
                if (!queue)
                    return;
                next = queue.TakeNext(closeReady);
            }
            if (!next) {
                if (closeReady)
                    CleanUpSocket(sock, sessionID);
                return;
            }
            // 제약: 송신 담당은 m_posting으로 세션마다 하나뿐이라, 큐 락을 푼 뒤 WSASend를 걸어도 송신 순서가 섞이지 않는다.
            const SocketPostResult result = BeginSend(session->socket, *next);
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

    void IOCP::PostSend(STOverlappedEx* pOverlappedEx, uint64_t sessionID) {
        const SOCKET sock = pOverlappedEx->clientSocket;
        EnqueueSendResult status = EnqueueSendResult::Failed;
        {
            SendQueue::Access target = sessionManager.GetSendQueue(sock, sessionID);
            if (target)
                status = target.Enqueue(pOverlappedEx);
        }
        if (status == EnqueueSendResult::Ready) {
            DrainSendQueue(sock, sessionID);
        }
        else if (status == EnqueueSendResult::Failed) {
            overlappedExPool.Return(pOverlappedEx);
        }
        else if (status == EnqueueSendResult::QueueFull) {
            Core::errorLogger->LogWarn("IOCP", "send queue full, packet dropped", {{"func", __func__}, {"session", sessionID}});
            overlappedExPool.Return(pOverlappedEx);
        }
    }

    STOverlappedEx* IOCP::PrepareSend(uint64_t sessionID) {
        if (!m_isRunning.load(std::memory_order_relaxed))
            return nullptr;
        SOCKET clientSocket = sessionManager.GetSocket(sessionID);
        if (clientSocket == INVALID_SOCKET) {
            return nullptr;
        }
        STOverlappedEx* pOverlappedEx = overlappedExPool.Acquire();
        if (!pOverlappedEx)
            return nullptr;
        pOverlappedEx->op = IOOperation::SEND;
        pOverlappedEx->clientSocket = clientSocket;
        pOverlappedEx->sessionID = sessionID;
        pOverlappedEx->wsaBuf.resize(1);
        return pOverlappedEx;
    }

    void IOCP::SendData(uint64_t sessionID, std::shared_ptr<Core::IPacket> packet)
    {
		STOverlappedEx* pOverlappedEx = PrepareSend(sessionID);
        if (!pOverlappedEx)
            return;
        pOverlappedEx->wsaBuf[0].len = packet->GetLength();
        pOverlappedEx->wsaBuf[0].buf = reinterpret_cast<char*>(packet->GetBuffer());
        pOverlappedEx->sharedPacket = packet;
        PostSend(pOverlappedEx, sessionID);
    }

    void IOCP::SendDataChunks(uint64_t sessionID, std::shared_ptr<Core::IPacket> packet, std::vector<std::shared_ptr<Core::IPacket>>& packetChunks)
    {
        STOverlappedEx* pOverlappedEx = PrepareSend(sessionID);
        if (!pOverlappedEx)
            return;
        pOverlappedEx->wsaBuf[0].len = packet->GetLength();
        pOverlappedEx->wsaBuf[0].buf = reinterpret_cast<char*>(packet->GetBuffer());
        pOverlappedEx->sharedPacket = packet;
        pOverlappedEx->packetChunks = packetChunks;
        for (auto& chunk : packetChunks)
        {
            pOverlappedEx->wsaBuf.emplace_back(chunk->GetLength(), reinterpret_cast<char*>(chunk->GetBuffer()));
        }
        PostSend(pOverlappedEx, sessionID);
    }

    void IOCP::SendDataUnique(uint64_t sessionID, std::unique_ptr<Core::IPacket, Core::PacketDeleter> packet)
    {
        STOverlappedEx* pOverlappedEx = PrepareSend(sessionID);
        if (!pOverlappedEx)
            return;
        pOverlappedEx->wsaBuf[0].len = packet->GetLength();
        pOverlappedEx->wsaBuf[0].buf = reinterpret_cast<char*>(packet->GetBuffer());
        pOverlappedEx->uniquePacket = std::move(packet);
        PostSend(pOverlappedEx, sessionID);
    }

    SocketPostResult IOCP::BeginSend(SessionSocket& socket, STOverlappedEx* pOverlappedEx) {
        ZeroMemory(&pOverlappedEx->wsaOverlapped, sizeof(WSAOVERLAPPED));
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

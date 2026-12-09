module;

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>
#include <mswsock.h>
#include <utility>
#include <memory>
#include <optional>
#include <shared_mutex>
#include <string>
#include <vector>

module Net.IOCP;
import Net.OverlappedExPool;
import Net.SessionManager;
import Net.SendQueue;
import Net.Config;
import Core.Interface.IPacket;

namespace Net {
    void IOCP::HandleSendCompletion(STOverlappedEx* work, DWORD bytesTransferred) {
        const SOCKET sock = work->clientSocket;
        const uint64_t sessionID = work->sessionID;
        if (static_cast<int>(bytesTransferred) < work->totalBytes) {
            Core::errorLogger->LogWarn("IOCP", "partial send completion, disconnect", {{"func", __func__}, {"session", sessionID},
                {"sent", bytesTransferred}, {"total", work->totalBytes}});
            overlappedExPool->Return(work);
            CleanUpSocket(sock, sessionID);
            return;
        }
        overlappedExPool->Return(work);
        bool posting = false;
        {
            SendQueueAccess target = sessionManager->GetSendQueue(sock, sessionID);
            if (target.queue)
                posting = target.queue->Complete();
        }
        if (posting)
            DrainSendQueue(sock, sessionID);
    }

    void IOCP::DrainSendQueue(SOCKET sock, uint64_t sessionID) {
        while (true) {
            std::optional<STOverlappedEx*> next;
            {
                SendQueueAccess target = sessionManager->GetSendQueue(sock, sessionID);
                if (target.queue)
                    next = target.queue->TakeNext();
            }
            if (!next || !BeginSend(*next))
                return;
        }
    }

    void IOCP::PostSend(STOverlappedEx* pOverlappedEx, uint64_t sessionID) {
        const SOCKET sock = pOverlappedEx->clientSocket;
        EnqueueSendResult status = EnqueueSendResult::Failed;
        {
            SendQueueAccess target = sessionManager->GetSendQueue(sock, sessionID);
            if (target.queue)
                status = target.queue->Enqueue(pOverlappedEx);
        }
        if (status == EnqueueSendResult::Ready) {
            DrainSendQueue(sock, sessionID);
        }
        else if (status == EnqueueSendResult::Failed) {
            overlappedExPool->Return(pOverlappedEx);
        }
        else if (status == EnqueueSendResult::QueueFull) {
            Core::errorLogger->LogWarn("IOCP", "send queue full, packet dropped", {{"func", __func__}, {"session", sessionID}});
            overlappedExPool->Return(pOverlappedEx);
        }
    }

    STOverlappedEx* IOCP::PrepareSend(uint64_t sessionID) {
        if (!m_isRunning.load(std::memory_order_relaxed))
            return nullptr;
        SOCKET clientSocket = sessionManager->GetSocket(sessionID);
        if (clientSocket == INVALID_SOCKET) {
            return nullptr;
        }
        STOverlappedEx* pOverlappedEx = overlappedExPool->Acquire();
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

    bool IOCP::BeginSend(STOverlappedEx* pOverlappedEx) {
        std::shared_lock lock(m_socketOperations);
        const SOCKET sock = pOverlappedEx->clientSocket;
        const uint64_t sessionID = pOverlappedEx->sessionID;
        if (!m_isRunning.load(std::memory_order_relaxed) || sessionManager->GetSession(sock) != sessionID) {
            overlappedExPool->Return(pOverlappedEx);
            return false;
        }

        ZeroMemory(&pOverlappedEx->wsaOverlapped, sizeof(WSAOVERLAPPED));
        pOverlappedEx->totalBytes = 0;
        for (auto& buf : pOverlappedEx->wsaBuf)
            pOverlappedEx->totalBytes += buf.len;
        m_pendingIO.fetch_add(1);
        const int result = WSASend(sock, pOverlappedEx->wsaBuf.data(), (DWORD)pOverlappedEx->wsaBuf.size(), 0, 0, &pOverlappedEx->wsaOverlapped, NULL);
        if (result != SOCKET_ERROR)
            return true;
        int err = WSAGetLastError();
        if (err == WSA_IO_PENDING)
            return true;
        overlappedExPool->Return(pOverlappedEx);
        lock.unlock();
        CleanUpSocket(sock, sessionID);
        Core::errorLogger->LogWarn("IOCP", "WSASend failed: ", {{"func", __func__}, {"socket", sock}, {"error message", std::to_string(err)}});
        CompleteIO();
        return false;
    }

}

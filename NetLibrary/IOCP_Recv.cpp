module;

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <cstddef>
#include <winsock2.h>
#include <windows.h>
#include <mswsock.h>
#include <shared_mutex>
#include <string>

module Net.IOCP;
import Net.OverlappedExPool;
import Net.Handler;
import Net.SessionManager;
import Net.PerfCollector;
import Net.Config;
import Net.ClientContext;

namespace Net {
    void IOCP::HandleRecvCompletion(STOverlappedEx* work, DWORD bytesTransferred, int index) {
        if (!m_receiving.load(std::memory_order_relaxed))
            return;
        const SOCKET clientSocket = work->clientSocket;
        if (bytesTransferred == 0) {
            Core::sysLogger->LogInfo("IOCP", "Client FIN received", {{"func", __func__}, {"socket", clientSocket}});
            CleanUpSocket(clientSocket, work->sessionID);
            return;
        }
        if (work->receiveContext != nullptr && work->receiveContext->IsSessionAlive(work->sessionID)) {
            perfCollector->AddRecvCnt(index);
            netHandler->OnRecv(work->receiveContext, work->sessionID, clientSocket,
                reinterpret_cast<std::byte*>(work->wsaBuf[0].buf), bytesTransferred);

            if (work->receiveContext->IsSessionAlive(work->sessionID) && !PostRecv(clientSocket, work->sessionID)) {
                Core::errorLogger->LogWarn("IOCP", "Post Receive Failed(recv)", {{"func", __func__}, {"socket", clientSocket}});
                CleanUpSocket(clientSocket, work->sessionID);
            }
        }
    }

    bool IOCP::PostRecv(SOCKET clientSocket, uint64_t sessionID)
    {
        std::shared_lock lock(m_socketOperations);
        if (!m_isRunning.load(std::memory_order_relaxed) || !m_receiving.load(std::memory_order_relaxed))
            return false;
        DWORD dwBytesReceived = 0;
        DWORD dwFlags = 0;

        STOverlappedEx* pOverlappedEx = overlappedExPool->Acquire();
        if (!pOverlappedEx)
            return false;
        pOverlappedEx->op = IOOperation::RECV;
        pOverlappedEx->clientSocket = clientSocket;
        pOverlappedEx->wsaBuf.resize(1);
        std::byte* buf = nullptr;
        IReceiveContext* receiveContext = sessionManager->GetContext(clientSocket);
        if (!receiveContext) {
            Core::errorLogger->LogWarn("IOCP", "PostRecv failed: receiveContext is null", {{"func", __func__}, {"socket", clientSocket}});
            overlappedExPool->Return(pOverlappedEx);
            return false;
        }
        uint16_t bufferLength = receiveContext->BeginRecvIO(sessionID, buf);
        if (bufferLength == 0) {
            Core::errorLogger->LogWarn("IOCP", "can't allocate buffer", {{"func", __func__}, {"socket", clientSocket}});
            overlappedExPool->Return(pOverlappedEx);
            return false;
        }
        pOverlappedEx->receiveContext = receiveContext;
        pOverlappedEx->sessionID = sessionID;
        pOverlappedEx->wsaBuf[0].len = bufferLength;
        pOverlappedEx->wsaBuf[0].buf = reinterpret_cast<char*>(buf);

        m_pendingIO.fetch_add(1);
        int result = WSARecv(clientSocket, &pOverlappedEx->wsaBuf[0], 1, &dwBytesReceived, &dwFlags, &pOverlappedEx->wsaOverlapped, NULL);

        if (result == SOCKET_ERROR) {
            int err = WSAGetLastError();
            if (err != WSA_IO_PENDING) {
                Core::errorLogger->LogError("IOCP", "WSAGetLastError ", {{"func", __func__}, {"socket", clientSocket}, {"error message", std::to_string(err)}});
                receiveContext->CompleteRecvIO(sessionID);
                overlappedExPool->Return(pOverlappedEx);
                CompleteIO();
                return false;
            }
        }
        return true;
    }
}

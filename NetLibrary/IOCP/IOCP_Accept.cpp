module;

#include <winsock2.h>
#include <windows.h>
#include <mswsock.h>

module Net.IOCP;
import <mutex>;
import <optional>;
import Net.IOCP.Overlapped.Pool;
import Net.IOCP.Handler;
import Net.Session;
import Net.Config;

namespace Net {
    void IOCP::HandleAcceptCompletion(STOverlappedEx* work) {
        const SOCKET clientSocket = work->clientSocket;
        overlappedExPool.ReturnAcceptBuf(work->wsaBuf[0].buf);
        {
            std::lock_guard lock(m_listenLock);
            if (!m_receiving.load(std::memory_order_relaxed) || !m_isRunning.load(std::memory_order_relaxed)) {
                closesocket(clientSocket);
                return;
            }
            setsockopt(clientSocket, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, (char*)&m_listenSock, sizeof(m_listenSock));
        }
        BOOL nodelay = TRUE;
        setsockopt(clientSocket, IPPROTO_TCP, TCP_NODELAY, (char*)&nodelay, sizeof(nodelay));
        if (ZERO_COPY_SEND) {
            int sendBufferSize = 0;
            if (setsockopt(clientSocket, SOL_SOCKET, SO_SNDBUF, (char*)&sendBufferSize, sizeof(sendBufferSize)) == SOCKET_ERROR)
                Core::errorLogger->LogWarn("IOCP", "SO_SNDBUF failed", {{"func", __func__}, {"socket", clientSocket}, {"error", WSAGetLastError()}});
        }

        if (CreateIoCompletionPort((HANDLE)clientSocket, m_hIOCP, (ULONG_PTR)clientSocket, 0) == nullptr) {
            closesocket(clientSocket);
            return;
        }
        const std::optional<uint64_t> sessionID = netHandler.OnAccept(clientSocket);
        if (!sessionID) {
            closesocket(clientSocket);
            PostAccept();
            return;
        }

        if (!PostRecv(clientSocket, *sessionID)) {
            Core::errorLogger->LogWarn("IOCP", "Post Receive Failed(accept)", {{"func", __func__}, {"socket", clientSocket}});
            CleanUpSocket(clientSocket, *sessionID);
        }
        PostAccept();
    }

    void IOCP::PostAccept()
    {
        // 제약: m_isRunning 확인부터 AcceptEx까지 m_listenLock 안에서 해야, CleanUp이 listen 소켓을 닫은 뒤 AcceptEx를 걸지 않는다.
        std::lock_guard lock(m_listenLock);
        if (!m_isRunning.load(std::memory_order_relaxed) || !m_receiving.load(std::memory_order_relaxed))
            return;
        SOCKET clientSocket = WSASocket(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
        if (clientSocket == INVALID_SOCKET) {
            Core::errorLogger->LogWarn("IOCP", "failed to create client socket", {{"func", __func__}});
            return;
        }

        STOverlappedEx* pOverlappedEx = overlappedExPool.Acquire();
        if (!pOverlappedEx) {
            Core::errorLogger->LogWarn("IOCP", "failed to acquire overlappedEx", {{"func", __func__}});
            closesocket(clientSocket);
            return;
        }
        ZeroMemory(&pOverlappedEx->wsaOverlapped, sizeof(WSAOVERLAPPED));
        pOverlappedEx->op = IOOperation::ACCEPT;
        pOverlappedEx->clientSocket = clientSocket;
        pOverlappedEx->wsaBuf.resize(1);
        pOverlappedEx->wsaBuf[0].buf = overlappedExPool.AcquireAcceptBuffer();
        if (pOverlappedEx->wsaBuf[0].buf == nullptr) {
            // 제약: 걸려 있는 AcceptEx는 PREPOSTED_ACCEPTS개를 넘지 않으므로, 버퍼가 모자라면 그 전제가 깨진 것이다.
            Core::errorLogger->LogError("IOCP", "Failed to acquire Accept Buffer", {{"func", __func__}});
            overlappedExPool.Return(pOverlappedEx);
            closesocket(clientSocket);
            return;
        }
        DWORD bytesReceived = 0;
        m_pendingIO.fetch_add(1);
        BOOL bRet = m_lpfnAcceptEx(
            m_listenSock,
            clientSocket,
            pOverlappedEx->wsaBuf[0].buf,
            0,
            sizeof(SOCKADDR_IN) + 16,
            sizeof(SOCKADDR_IN) + 16,
            &bytesReceived,
            (LPOVERLAPPED)pOverlappedEx
        );

        if (bRet == FALSE) {
            int err = WSAGetLastError();
            if (err != ERROR_IO_PENDING) {
                Core::errorLogger->LogError("IOCP", "Critical: failed to post AcceptEx", {{"func", __func__}, {"error", err}});
                fatalError.store(true, std::memory_order_relaxed);
                cv.notify_one();
                overlappedExPool.ReturnAcceptBuf(pOverlappedEx->wsaBuf[0].buf);
                overlappedExPool.Return(pOverlappedEx);
                closesocket(clientSocket);
                CompleteIO();
            }
        }
    }
}

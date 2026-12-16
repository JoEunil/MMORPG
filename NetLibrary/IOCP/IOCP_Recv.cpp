module;

#include <cstddef>
#include <winsock2.h>
#include <windows.h>
#include <mswsock.h>

module Net.IOCP;
import <span>;
import <string>;
import Net.IOCP.Overlapped.Pool;
import Net.IOCP.Handler;
import <optional>;
import Net.Session;
import Net.Session.Socket;
import Net.ClientContext;
import Net.PerfCollector;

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
            perfCollector.AddRecvCnt(index);
            netHandler.OnRecv(work->receiveContext, work->sessionID, clientSocket,
                reinterpret_cast<std::byte*>(work->wsaBuf[0].buf), static_cast<uint16_t>(bytesTransferred));

            if (work->receiveContext->IsSessionAlive(work->sessionID) && !PostRecv(clientSocket, work->sessionID)) {
                Core::errorLogger->LogWarn("IOCP", "Post Receive Failed(recv)", {{"func", __func__}, {"socket", clientSocket}});
                CleanUpSocket(clientSocket, work->sessionID);
            }
        }
    }

    bool IOCP::PostRecv(SOCKET clientSocket, uint64_t sessionID)
    {
        if (!m_isRunning.load(std::memory_order_relaxed) || !m_receiving.load(std::memory_order_relaxed))
            return false;
        STOverlappedEx* pOverlappedEx = overlappedExPool.Acquire();
        if (!pOverlappedEx)
            return false;
        pOverlappedEx->op = IOOperation::RECV;
        pOverlappedEx->clientSocket = clientSocket;
        pOverlappedEx->wsaBuf.resize(1);
        const std::optional<SessionRef> session = sessionManager.FindSession(clientSocket, sessionID);
        if (!session) {
            Core::errorLogger->LogWarn("IOCP", "PostRecv failed: session not found", {{"func", __func__}, {"socket", clientSocket}});
            overlappedExPool.Return(pOverlappedEx);
            return false;
        }
        ClientContext& receiveContext = session->context;
        const std::span<std::byte> buffer = receiveContext.BeginRecvIO(sessionID);
        if (buffer.empty()) {
            Core::errorLogger->LogWarn("IOCP", "can't allocate buffer", {{"func", __func__}, {"socket", clientSocket}});
            overlappedExPool.Return(pOverlappedEx);
            return false;
        }
        pOverlappedEx->receiveContext = &receiveContext;
        pOverlappedEx->sessionID = sessionID;
        pOverlappedEx->wsaBuf[0].len = static_cast<ULONG>(buffer.size());
        pOverlappedEx->wsaBuf[0].buf = reinterpret_cast<char*>(buffer.data());

        m_pendingIO.fetch_add(1);
        if (session->socket.Recv(sessionID, *pOverlappedEx) != SocketPostResult::Posted) {
            receiveContext.CompleteRecvIO(sessionID);
            overlappedExPool.Return(pOverlappedEx);
            CompleteIO();
            return false;
        }
        return true;
    }
}

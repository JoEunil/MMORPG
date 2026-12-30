module;

#include <Ws2tcpip.h>
#include <winsock2.h>
#include <windows.h>
#include <mswsock.h>

module Net.IOCP;
import <limits>;
import <charconv>;
import <algorithm>;
import <sstream>;
import <string>;
import <mutex>;
import <thread>;
import Net.IOCP.Overlapped.Pool;
import Net.IOCP.Handler;
import Net.Config;

namespace Net {
    bool IOCP::Start()
    {
        if (!CreateListenSocket())
            return false;
        m_hIOCP = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 0);
        if (m_hIOCP == nullptr) {
            Core::errorLogger->LogError("IOCP", "Failed to create IOCP", {{"func", __func__}});
            return false;
        }

        if (CreateIoCompletionPort((HANDLE)m_listenSock, m_hIOCP, (ULONG_PTR)m_listenSock, 0) == NULL) {
            Core::errorLogger->LogError("IOCP", "Failed to associate listen socket with IOCP", {{"func", __func__}});
            return false;
        }

        GUID guidAcceptEx = WSAID_ACCEPTEX;
        DWORD bytes = 0;
        int result = WSAIoctl(m_listenSock, SIO_GET_EXTENSION_FUNCTION_POINTER, &guidAcceptEx, sizeof(guidAcceptEx),
            &m_lpfnAcceptEx, sizeof(m_lpfnAcceptEx), &bytes, NULL, NULL);
        if (result == SOCKET_ERROR) {
            Core::errorLogger->LogError("IOCP", "AcceptEx ioctl failed", {{"func", __func__}});
            return false;
        }

        if (!CreateWorkerThread()) {
            Core::errorLogger->LogError("IOCP", "Worker thread creation failed.", {{"func", __func__}});
            return false;
        }

        m_receiving.store(true, std::memory_order_relaxed);
        for (int i = 0; i < PREPOSTED_ACCEPTS; i++)
        {
            PostAccept();
        }
        return true;
    }

    bool IOCP::CreateListenSocket()
    {
        m_listenSock = WSASocket(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
        if (m_listenSock == INVALID_SOCKET) {
            Core::errorLogger->LogError("IOCP", "Create Listen socket Failed", {{"func", __func__}});
            return false;
        }
        sockaddr_in serverAddr;
        ZeroMemory(&serverAddr, sizeof(serverAddr));
        serverAddr.sin_family = AF_INET;
        inet_pton(AF_INET, LISTEN_ADDRESS, &serverAddr.sin_addr);
        uint16_t listenPort = LISTEN_PORT;
        char configuredPort[6]{};
        SetLastError(ERROR_SUCCESS);
        const DWORD length = GetEnvironmentVariableA("MMORPG_GAME_PORT", configuredPort, sizeof(configuredPort));
        if (length == 0 && GetLastError() != ERROR_ENVVAR_NOT_FOUND) {
            Core::errorLogger->LogError("IOCP", "MMORPG_GAME_PORT cannot be empty or unreadable.", {{"func", __func__}});
            return false;
        }
        if (length != 0) {
            unsigned parsedPort = 0;
            const auto parsed = std::from_chars(configuredPort, configuredPort + std::min(length, DWORD{5}), parsedPort);
            if (length >= sizeof(configuredPort) || parsed.ec != std::errc{} ||
                parsed.ptr != configuredPort + length || parsedPort == 0 || parsedPort > std::numeric_limits<uint16_t>::max()) {
                Core::errorLogger->LogError("IOCP", "MMORPG_GAME_PORT must be an integer from 1 to 65535.", {{"func", __func__}});
                return false;
            }
            listenPort = static_cast<uint16_t>(parsedPort);
        }
        serverAddr.sin_port = htons(listenPort);

        if (bind(m_listenSock, (SOCKADDR*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR) {
            Core::errorLogger->LogError("IOCP", "Server socket bind failed.", {{"func", __func__}});
            return false;
        }

        Core::sysLogger->LogInfo("IOCP", "Server socket bind success.", {{"func", __func__}});
        if (listen(m_listenSock, SOMAXCONN) == SOCKET_ERROR) {
            Core::errorLogger->LogError("IOCP", "Server socket listen failed.", {{"func", __func__}});
            return false;
        }
        Core::sysLogger->LogInfo("IOCP", "Server socket listen success.", {{"func", __func__}});
        return true;
    }

    bool IOCP::CreateWorkerThread() {
        m_isRunning.store(true, std::memory_order_relaxed);
        m_threads.resize(IOCP_THREADPOOL_SIZE);
        static const int kIocpCores[] = { 1, 3, 5, 7, 8, 9, 10, 11 };
        constexpr int kIocpCoreCount = sizeof(kIocpCores) / sizeof(kIocpCores[0]);
        for (int i = 0; i < IOCP_THREADPOOL_SIZE; i++)
        {
            m_threads[i] = std::thread(&IOCP::WorkerThreadFunc, this, i);
            HANDLE h = (HANDLE)m_threads[i].native_handle();
            int core = kIocpCores[i % kIocpCoreCount];
            if (SetThreadAffinityMask(h, (DWORD_PTR)1 << core) == 0)
                Core::errorLogger->LogWarn("IOCP", "SetThreadAffinityMask failed", {{"func", __func__}, {"worker", i}, {"core", core}, {"err", (uint64_t)GetLastError()}});
            else
                Core::sysLogger->LogInfo("IOCP", "worker pinned", {{"func", __func__}, {"worker", i}, {"core", core}});
        }
        return true;
    }

    void IOCP::CleanUp()
    {
        const bool wasRunning = m_isRunning.exchange(false);
        if (!wasRunning && m_listenSock == INVALID_SOCKET && m_hIOCP == nullptr)
            return;
        Core::sysLogger->LogInfo("IOCP", "IOCP CleanUp", {{"func", __func__}});
        {
            std::lock_guard lock(m_listenLock);
            m_receiving.store(false, std::memory_order_relaxed);
            if (m_listenSock != INVALID_SOCKET)
                closesocket(m_listenSock);
        }
        if (wasRunning)
            sessionSocketCloser.CloseSockets();

        // 제약: 소켓을 닫아야 남은 I/O의 취소 completion이 돌아온다. 그때까지 커널이 버퍼를 빌려 쓰므로, m_pendingIO가 0이 된 뒤에 워커를 멈춘다.
        for (auto pending = m_pendingIO.load(); pending != 0; pending = m_pendingIO.load())
            m_pendingIO.wait(pending);

        for (const auto& thread : m_threads) {
            if (thread.joinable() && !PostQueuedCompletionStatus(m_hIOCP, 0, 0, nullptr)) {
                Core::errorLogger->LogError("IOCP", "Failed to post worker shutdown completion", {{"func", __func__}, {"error", GetLastError()}});
                if (m_hIOCP != nullptr) {
                    CloseHandle(m_hIOCP);
                    m_hIOCP = nullptr;
                }
                break;
            }
        }
        for (auto& thread : m_threads) {
            if (thread.joinable()) {
                thread.join();
            }
            Core::sysLogger->LogInfo("IOCP", "iocp worker threads stopped", {{"func", __func__}});
        }
        if (m_hIOCP != nullptr) {
            CloseHandle(m_hIOCP);
            m_hIOCP = nullptr;
        }
        // 제약: 워커가 모두 끝난 뒤에 지워야, accept 완료 처리가 읽는 m_listenSock과 겹치지 않는다.
        m_listenSock = INVALID_SOCKET;
    }

    void IOCP::CompleteIO() {
        if (m_pendingIO.fetch_sub(1) == 1)
            m_pendingIO.notify_all();
    }

    void IOCP::WorkerThreadFunc(const int index)
    {
        auto tid = std::this_thread::get_id();
        std::stringstream ss;
        ss << tid;
        Core::sysLogger->LogInfo("IOCP", "iocp worker thread started", {{"func", __func__}, {"threadID", ss.str()}, {"thread index", index}});

        while (true)
        {
            DWORD bytesTransferred;
            ULONG_PTR completionKey;
            LPOVERLAPPED pOverlapped = nullptr;

            BOOL result = GetQueuedCompletionStatus(m_hIOCP, &bytesTransferred, &completionKey, &pOverlapped, INFINITE);
            if (pOverlapped == nullptr)
            {
                if (!m_isRunning.load(std::memory_order_relaxed))
                    break;
                Core::errorLogger->LogError("IOCP", "GQCS failed without completion", {{"func", __func__}, {"error", GetLastError()}});
                fatalError.store(true, std::memory_order_relaxed);
                cv.notify_one();
                break;
            }

            STOverlappedEx* pOverlappedEx = static_cast<STOverlappedEx*>(pOverlapped);
            SOCKET clientSocket = pOverlappedEx->clientSocket;

            if (!m_isRunning.load(std::memory_order_relaxed)) {
                if (pOverlappedEx->op == IOOperation::ACCEPT) {
                    overlappedExPool.ReturnAcceptBuf(pOverlappedEx->wsaBuf[0].buf);
                    closesocket(clientSocket);
                }
            }
            else if (result == FALSE)
            {
                DWORD err = GetLastError();
                Core::errorLogger->LogWarn("IOCP", "GetQueuedCompletionStatus failed", {{"func", __func__}, {"error code", std::to_string(err)}, {"socket", clientSocket}});

                if (pOverlappedEx->op == IOOperation::ACCEPT) {
                    overlappedExPool.ReturnAcceptBuf(pOverlappedEx->wsaBuf[0].buf);
                    closesocket(clientSocket); // 세션 등록 전이라 SessionSocket 없이 직접 닫는다.
                    if (m_isRunning.load(std::memory_order_relaxed))
                        PostAccept();
                }
                else {
                    CleanUpSocket(clientSocket, pOverlappedEx->sessionID);
                }
            }
            else if (pOverlappedEx->op == IOOperation::SEND) {
                HandleSendCompletion(pOverlappedEx, bytesTransferred);
                CompleteIO();
                continue;
            }
            else if (pOverlappedEx->op == IOOperation::ACCEPT) {
                HandleAcceptCompletion(pOverlappedEx);
            }
            else {
                HandleRecvCompletion(pOverlappedEx, bytesTransferred, index);
            }
            if (pOverlappedEx->op == IOOperation::RECV && pOverlappedEx->receiveContext != nullptr)
                pOverlappedEx->receiveContext->CompleteRecvIO(pOverlappedEx->sessionID);
            overlappedExPool.Return(pOverlappedEx);
            CompleteIO();
        }
    }

    void IOCP::CleanUpSocket(SOCKET clientSocket, uint64_t expectedSessionID)
    {
        if (netHandler.OnDisconnect(clientSocket, expectedSessionID))
            Core::sysLogger->LogInfo("IOCP", "Disconnect", {{"func", __func__}, {"socket", clientSocket}});
    }

    void IOCP::AbortSocket(SOCKET clientSocket, uint64_t expectedSessionID) {
        if (clientSocket == INVALID_SOCKET)
            return;
        Core::sysLogger->LogInfo("IOCP", "Abort Socket", {{"func", __func__}, {"socket", clientSocket}});
        CleanUpSocket(clientSocket, expectedSessionID);
    }
}

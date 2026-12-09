module;

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <limits>
#include <Ws2tcpip.h>
#include <charconv>
#include <winsock2.h>
#include <windows.h>
#include <mswsock.h>
#include <algorithm>
#include <sstream>
#include <string>
#include <mutex>
#include <thread>

module Net.IOCP;
import Net.OverlappedExPool;
import Net.Handler;
import Net.PerfCollector;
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
        // IOCP 핸들 생성

        if (CreateIoCompletionPort((HANDLE)m_listenSock, m_hIOCP, (ULONG_PTR)m_listenSock, 0) == NULL) {
            Core::errorLogger->LogError("IOCP", "Failed to associate listen socket with IOCP", {{"func", __func__}});
            return false;
        }
        // 서버 소켓을 IOCP 큐에 등록 (AcceptEx)

        GUID guidAcceptEx = WSAID_ACCEPTEX;
        DWORD bytes = 0;

        int result = WSAIoctl(
            m_listenSock,
            SIO_GET_EXTENSION_FUNCTION_POINTER, // 제어 명령 ( 함수 포인터 가져오기)
            &guidAcceptEx,// 어떤 함수인지
            sizeof(guidAcceptEx),
            &m_lpfnAcceptEx,// 받아올 포인터
            sizeof(m_lpfnAcceptEx),
            &bytes,
            NULL,
            NULL
        );
        // AcceptEx 함수 포인터를 가져오기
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
        // 서버 소켓 생성
        m_listenSock = WSASocket(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
        if (m_listenSock == INVALID_SOCKET) {
            Core::errorLogger->LogError("IOCP", "Create Listen socket Failed", {{"func", __func__}});
            return false;
        }
        // 서버 소켓 바인딩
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
            const auto parsed = std::from_chars(configuredPort, configuredPort + (std::min)(length, DWORD{5}), parsedPort);
            if (length >= sizeof(configuredPort) || parsed.ec != std::errc{} ||
                parsed.ptr != configuredPort + length || parsedPort == 0 || parsedPort > (std::numeric_limits<uint16_t>::max)()) {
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
        // 서버 소켓 리스닝
        if (listen(m_listenSock, SOMAXCONN) == SOCKET_ERROR) {
            Core::errorLogger->LogError("IOCP", "Server socket listen failed.", {{"func", __func__}});
            return false;
        }
        Core::sysLogger->LogInfo("IOCP", "Server socket listen success.", {{"func", __func__}});
        return true;
    }
    //Waiting Thread Queue에서 대기할 쓰레드들 생성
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
        {
            // Let submissions finish before closing sockets, but keep the workers draining.
            std::unique_lock lock(m_socketOperations);
            const bool wasRunning = m_isRunning.exchange(false, std::memory_order_relaxed);
            if (!wasRunning && m_listenSock == INVALID_SOCKET && m_hIOCP == nullptr)
                return;
            Core::sysLogger->LogInfo("IOCP", "IOCP CleanUp", {{"func", __func__}});
            m_receiving.store(false, std::memory_order_relaxed);
            if (m_listenSock != INVALID_SOCKET) {
                closesocket(m_listenSock);
                m_listenSock = INVALID_SOCKET;
            }
            if (wasRunning)
                sessionSocketCloser->CloseSockets();
        }

        // Socket close initiates cancellation. Buffers remain borrowed until completion.
        for (auto pending = m_pendingIO.load(); pending != 0; pending = m_pendingIO.load())
            m_pendingIO.wait(pending);

        bool portClosed = false;
        for (const auto& thread : m_threads) {
            if (thread.joinable() && !PostQueuedCompletionStatus(m_hIOCP, 0, 0, nullptr)) {
                Core::errorLogger->LogError("IOCP", "Failed to post worker shutdown completion", {{"func", __func__}, {"error", GetLastError()}});
                portClosed = CloseHandle(m_hIOCP) != FALSE;
                break;
            }
        }
        for (auto& thread : m_threads) {
            if (thread.joinable()) {
                thread.join();
            }
            Core::sysLogger->LogInfo("IOCP", "iocp worker threads stopped", {{"func", __func__}});
        }
        if (m_hIOCP != nullptr && !portClosed)
            CloseHandle(m_hIOCP);
        m_hIOCP = nullptr;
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
            ULONG_PTR completionKey;  // socket
            LPOVERLAPPED pOverlapped = nullptr;

            BOOL result = GetQueuedCompletionStatus(m_hIOCP,
                &bytesTransferred, //실제로 전송된 바이트
                &completionKey,
                &pOverlapped,
                INFINITE // 대기할시간
            );
            // 블로킹 함수라서 작업이 들어올 떄까지 기다린다.
            if (pOverlapped == nullptr)
            {
                if (!m_isRunning.load(std::memory_order_relaxed))
                    break;
                Core::errorLogger->LogError("IOCP", "GQCS failed without completion", {{"func", __func__}, {"error", GetLastError()}});
                // GQCS 호출 자체가 실패해서 완료를 하나도 꺼내지 못한 경우
                // 포트가 닫힌 경우여서 종료 처리
                fatalError->store(true, std::memory_order_relaxed);
                cv->notify_one();
                break;
            }

            STOverlappedEx* pOverlappedEx = reinterpret_cast<STOverlappedEx*>(pOverlapped);
            SOCKET clientSocket = pOverlappedEx->clientSocket;

            if (!m_isRunning.load(std::memory_order_relaxed)) {
                if (pOverlappedEx->op == IOOperation::ACCEPT) {
                    overlappedExPool->ReturnAcceptBuf(pOverlappedEx->wsaBuf[0].buf);
                    closesocket(clientSocket);
                }
            }
            else if (result == FALSE)
            {
                DWORD err = GetLastError();
                Core::errorLogger->LogWarn("IOCP", "GetQueuedCompletionStatus failed", {{"func", __func__}, {"error code", std::to_string(err)}, {"socket", clientSocket}});

                if (pOverlappedEx->op == IOOperation::ACCEPT) {
                    overlappedExPool->ReturnAcceptBuf(pOverlappedEx->wsaBuf[0].buf);
                    closesocket(clientSocket); // 세션 등록 전 소켓 — 직접 닫기
                    if (m_isRunning.load(std::memory_order_relaxed))
                        PostAccept();          // accept 슬롯 보충
                }
                else {
                    CleanUpSocket(clientSocket, pOverlappedEx->sessionID); // RECV/SEND: 등록된 세션 정리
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
            overlappedExPool->Return(pOverlappedEx);
            CompleteIO();
        }
    }

    void IOCP::CleanUpSocket(SOCKET clientSocket, uint64_t expectedSessionID)
    {
        std::unique_lock lock(m_socketOperations);
        if (m_isRunning.load(std::memory_order_relaxed) && netHandler->OnDisConnect(clientSocket, expectedSessionID))
        {
            // 여러 스레드에서 동시에 호출될 수 있지만,
            // NetHandler가 Disconnect를 단일 책임으로 관리하여 멱등성이 보장됨.
            // 중복으로 CleanUp 요청이 와도 최초 1회만 true를 반환함.
            Core::sysLogger->LogInfo("IOCP", "Disconnect", {{"func", __func__}, {"socket", clientSocket}});
            if (!CancelIoEx((HANDLE)clientSocket, nullptr)) {
                int err = GetLastError();
                Core::errorLogger->LogWarn("IOCP", "CancelIoEx failed", {{"func", __func__}, {"socket", clientSocket}, {"error", err}});
            } // 취소 completion이 회수될 때까지 RECV Context는 pendingIOCnt로 유지
            closesocket(clientSocket);
        }
    }

    void IOCP::AbortSocket(SOCKET clientSocket, uint64_t expectedSessionID) {
        if (clientSocket == INVALID_SOCKET)
            return;
        Core::sysLogger->LogInfo("IOCP", "Abort Socket", {{"func", __func__}, {"socket", clientSocket}});
        CleanUpSocket(clientSocket, expectedSessionID);
    }
}

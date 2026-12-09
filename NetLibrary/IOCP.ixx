module;

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#pragma comment(lib, "ws2_32")
#pragma comment(lib, "mswsock.lib")
#include <winsock2.h>
#include <mswsock.h>
#include <thread>
#include <atomic>
#include <cstdint>
#include <condition_variable>
#include <memory>
#include <shared_mutex>
#include <vector>
#include <mutex>
#include <windows.h>

export module Net.IOCP;
import Net.Initializer.Declaration;
import Net.Config;
import Net.IAbortSocket;
import Net.ISessionSocketCloser;
import Net.STOverlappedEx;
import Net.SendQueue;
import Net.OverlappedExPool;
import Net.Handler;
import Net.SessionManager;
import Net.PerfCollector;
export import Core.Interface.INetworkSender;
export import Core.LoggerGlobal;

export namespace Net {
    class IOCP : public Core::INetworkSender, public IAbortSocket {
        HANDLE m_hIOCP = nullptr;
        std::vector<std::thread> m_threads;
        SOCKET m_listenSock = INVALID_SOCKET;
        LPFN_ACCEPTEX m_lpfnAcceptEx = nullptr; // AcceptEx 함수를 담을 함수 포인터

        std::atomic<bool> m_isRunning = false;
        std::atomic<bool> m_receiving = false;
        std::shared_mutex m_socketOperations;
        std::atomic<unsigned> m_pendingIO = 0;

        std::atomic<bool>* fatalError = nullptr;
        std::condition_variable* cv = nullptr;

        OverlappedExPool* overlappedExPool = nullptr;
        NetHandler* netHandler = nullptr;
        SessionManager* sessionManager = nullptr;
        ISessionSocketCloser* sessionSocketCloser = nullptr;
        NetPerfCollector* perfCollector = nullptr;
        void Initialize(OverlappedExPool* o, NetHandler* n, SessionManager* s, ISessionSocketCloser* sc,
            std::atomic<bool>* f, std::condition_variable* c, NetPerfCollector* p) {
            overlappedExPool = o;
            netHandler = n;
            sessionManager = s;
            sessionSocketCloser = sc;
            fatalError = f;
            cv = c;
            perfCollector = p;
        }
        bool IsReady() const {
            if (overlappedExPool == nullptr) {
                Core::sysLogger->LogError("IOCP", "overlappedExPool not initialized", {{"func", __func__}});
                return false;
            }
            if (netHandler == nullptr) {
                Core::sysLogger->LogError("IOCP", "netHandler not initialized", {{"func", __func__}});
                return false;
            }
            if (sessionSocketCloser == nullptr) {
                Core::sysLogger->LogError("IOCP", "sessionSocketCloser not initialized", {{"func", __func__}});
                return false;
            }
            if (fatalError == nullptr) {
                Core::sysLogger->LogError("IOCP", "fatalError not initialized", {{"func", __func__}});
                return false;
            }
            if (cv == nullptr) {
                Core::sysLogger->LogError("IOCP", "cv not initialized", {{"func", __func__}});
                return false;
            }
            if (perfCollector == nullptr) {
                Core::sysLogger->LogError("IOCP", "perfCollector not initialized", {{"func", __func__}});
                return false;
            }
           return true;
        }
        void WorkerThreadFunc(int index);
        void HandleRecvCompletion(STOverlappedEx* work, DWORD bytesTransferred, int index);
        void HandleAcceptCompletion(STOverlappedEx* work);
        void HandleSendCompletion(STOverlappedEx* work, DWORD bytesTransferred);
        bool CreateListenSocket();
        bool CreateWorkerThread();

        void CleanUpSocket(SOCKET clientSocket, uint64_t expectedSessionID);

        bool Start();
        void StopReceive() {
            m_receiving.store(false);
        }
        void CleanUp();
        void CompleteIO();

        void PostAccept();
        bool PostRecv(SOCKET clientSocket, uint64_t expectedSessionID);
        STOverlappedEx* PrepareSend(uint64_t sessionID);
        void PostSend(STOverlappedEx* o, uint64_t sessionID);
        void DrainSendQueue(SOCKET sock, uint64_t sessionID);
        bool BeginSend(STOverlappedEx* o);

        friend class Initializer;
    public:
        ~IOCP() {
            CleanUp();
        }
        void SendData(uint64_t sessionID, std::shared_ptr<Core::IPacket> packet) override;
        void SendDataChunks(uint64_t sessionID, std::shared_ptr<Core::IPacket> packet, std::vector<std::shared_ptr<Core::IPacket>>& chunks) override;
        void SendDataUnique(uint64_t sessionID, std::unique_ptr<Core::IPacket, Core::PacketDeleter> packet) override;

        void AbortSocket(SOCKET sock, uint64_t expectedSessionID) override;
    };
}

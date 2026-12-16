module;

#pragma comment(lib, "ws2_32")
#pragma comment(lib, "mswsock.lib")
#include <winsock2.h>
#include <mswsock.h>
#include <cstdint>
#include <windows.h>

export module Net.IOCP;
import <thread>;
import <atomic>;
import <condition_variable>;
import <memory>;
import <shared_mutex>;
import <vector>;
import <mutex>;
import Net.IOCP.IAbortSocket;
import Net.Session.ISessionSocketCloser;
import Net.IOCP.Overlapped;
import Net.IOCP.Overlapped.Pool;
import Net.IOCP.Handler;
import Net.Session;
import Net.PerfCollector;
import Core.Interface.INetworkSender;
import Core.LoggerGlobal;
import Core.Interface.IPacket;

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

        std::atomic<bool>& fatalError;
        std::condition_variable& cv;

        OverlappedExPool& overlappedExPool;
        NetHandler& netHandler;
        SessionManager& sessionManager;
        ISessionSocketCloser& sessionSocketCloser;
        NetPerfCollector& perfCollector;

        void WorkerThreadFunc(int index);
        void HandleRecvCompletion(STOverlappedEx* work, DWORD bytesTransferred, int index);
        void HandleAcceptCompletion(STOverlappedEx* work);
        void HandleSendCompletion(STOverlappedEx* work, DWORD bytesTransferred);
        bool CreateListenSocket();
        bool CreateWorkerThread();

        void CleanUpSocket(SOCKET clientSocket, uint64_t expectedSessionID);
        void CompleteIO();

        void PostAccept();
        bool PostRecv(SOCKET clientSocket, uint64_t expectedSessionID);
        STOverlappedEx* PrepareSend(uint64_t sessionID);
        void PostSend(STOverlappedEx* o, uint64_t sessionID);
        void DrainSendQueue(SOCKET sock, uint64_t sessionID);
        bool BeginSend(STOverlappedEx* o);

    public:
        IOCP(OverlappedExPool& o, NetHandler& n, SessionManager& s, ISessionSocketCloser& sc,
            std::atomic<bool>& f, std::condition_variable& c, NetPerfCollector& p)
            : fatalError(f), cv(c), overlappedExPool(o), netHandler(n), sessionManager(s),
              sessionSocketCloser(sc), perfCollector(p)
        {}
        ~IOCP() {
            CleanUp();
        }
        bool Start();
        void StopReceive() {
            m_receiving.store(false);
        }
        void CleanUp();
        void SendData(uint64_t sessionID, std::shared_ptr<Core::IPacket> packet) override;
        void SendDataChunks(uint64_t sessionID, std::shared_ptr<Core::IPacket> packet, std::vector<std::shared_ptr<Core::IPacket>>& chunks) override;
        void SendDataUnique(uint64_t sessionID, std::unique_ptr<Core::IPacket, Core::PacketDeleter> packet) override;
        void CloseAfterSend(uint64_t sessionID) override;

        void AbortSocket(SOCKET sock, uint64_t expectedSessionID) override;
    };
}

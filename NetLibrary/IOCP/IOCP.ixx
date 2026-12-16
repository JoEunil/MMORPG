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
import <vector>;
import <mutex>;
import Net.IOCP.IAbortSocket;
import Net.Session.ISessionSocketCloser;
import Net.IOCP.Overlapped;
import Net.IOCP.Overlapped.Pool;
import Net.IOCP.Handler;
import Net.Session;
import Net.Session.Socket;
import Net.PerfCollector;
import Core.Interface.INetworkSender;
import Core.LoggerGlobal;
import Core.Interface.IPacket;

export namespace Net {
    // 정책: 소켓 수명과 I/O 제출은 SessionSocket이 맡고, IOCP는 completion을 받아 송수신 흐름을 잇는다.
    // 정책: 종료는 두 단계다. StopReceive는 새 Accept·Recv만 막고 송신은 계속 처리한다. CleanUp은 listen 소켓과 세션 소켓을 닫고,
    //       남은 I/O를 모두 회수한 뒤 워커를 멈춘다.
    // 정책: 완료를 하나도 꺼내지 못한 GQCS 실패는 포트가 닫힌 것으로 보고 fatalError로 서버 종료를 요청한다.
    // 동기화: Send·Recv는 m_pendingIO를 먼저 올린 뒤 SessionSocket에 제출하고, 소켓이 닫혀 있으면 되돌린다.
    //         CleanUp은 CloseSockets로 모든 SessionSocket을 닫은 뒤 m_pendingIO가 0이 될 때까지 기다리므로, 그 뒤에는 새 I/O가 제출되지 않는다.
    //         Accept 제출과 listen 소켓 닫기는 m_listenLock으로 맞춘다.
    class IOCP : public Core::INetworkSender, public IAbortSocket {
        HANDLE m_hIOCP = nullptr;
        std::vector<std::thread> m_threads;
        SOCKET m_listenSock = INVALID_SOCKET;
        LPFN_ACCEPTEX m_lpfnAcceptEx = nullptr;

        std::atomic<bool> m_isRunning = false;
        std::atomic<bool> m_receiving = false;
        std::mutex m_listenLock;
        std::atomic<unsigned int> m_pendingIO = 0;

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
        SocketPostResult BeginSend(SessionSocket& socket, STOverlappedEx* o);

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

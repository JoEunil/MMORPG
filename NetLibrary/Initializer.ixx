module;

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <condition_variable>
#include <mutex>
#include <atomic>
#include <conio.h>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <chrono>

export module Net.Initializer;
import Net.Initializer.Declaration;
import Net.OverlappedExPool;
import Net.Handler;
import Net.IOCP;
import Net.ClientContext;
import Net.ClientContextPool;
import Net.PacketPool;
import Net.PacketFilter;
import Net.IAbortSocket;
import Net.PingManager;
import Net.SessionManager;
import Net.PerfCollector;
import Net.Config;
export import Core.Interface.ILogger;
export import Core.Interface.INetworkSender;
export import Core.Interface.IPacketPoolManager;
export import Core.Interface.ICachedClock;
export import Core.Interface.IPingPacketWriter;
export import Core.Interface.IPacketDispatcher;
import Core.LoggerGlobal;

// Keep the definition attached to the same module as its shared declaration.
export extern "C++" {
namespace Net {
    class Initializer {
        IOCP iocp;
        // 소멸 순서 주의: STOverlappedEx가 packetPoolManager 소유 풀의 패킷을 물고 있고,
        // ClientContext는 overlappedExPool의 overlapped를 물고 있음.
        // 선언 역순으로 소멸하므로 packetPoolManager → overlappedExPool → clientContextPool 순으로 선언해
        // 소멸 시 clientContextPool → overlappedExPool → packetPoolManager 순으로 파괴되게 함(자원 제공자가 더 늦게 파괴).
        PacketPoolManager packetPoolManager;
        OverlappedExPool overlappedExPool;
        NetHandler netHandler;
        std::atomic<bool> fatalError;
        ClientContextPool clientContextPool;
        std::condition_variable cv;
        std::mutex mutex;
        PingManager pingManager;
        SessionManager sessionManager;
        NetPerfCollector perfCollector;
        Core::ICachedClock* clock = nullptr;
    public:
        class Winsock {
            int startupError;

        public:
            Winsock() {
                WSADATA data{};
                startupError = ::WSAStartup(MAKEWORD(2, 2), &data);
            }
            ~Winsock() {
                if (startupError == 0)
                    ::WSACleanup();
            }

            Winsock(const Winsock&) = delete;
            Winsock& operator=(const Winsock&) = delete;

            int GetStartupError() const { return startupError; }
        };

        ~Initializer() {
            StopProducers();
            FinishShutdown();
		}
        void Initialize(Core::ICachedClock* c) {
            clock = c;
            clientContextPool.Initialize();
            ClientContext::Initialize(&overlappedExPool, &sessionManager);
            sessionManager.Initialize(&clientContextPool, clock);
            netHandler.Initialize(&sessionManager, &iocp);
            perfCollector.Initialize(&sessionManager, &packetPoolManager, &overlappedExPool,&clientContextPool);
        }
        void StopProducers() {
            pingManager.StopPing();
            iocp.StopReceive();
            perfCollector.Stop();
        }
        void FinishShutdown() {
            iocp.CleanUp();
        }

        void InjectDependencies(Core::IPacketDispatcher* packetDispatcher, Core::IPingPacketWriter* pingPacketWriter) {
            iocp.Initialize(&overlappedExPool, &netHandler, &sessionManager, &sessionManager, &fatalError, &cv, &perfCollector);
            pingManager.Initialize(static_cast<IAbortSocket*>(&iocp), &sessionManager,
                static_cast<Core::INetworkSender*>(&iocp), clock, pingPacketWriter);
            NetPacketFilter::Initialize(packetDispatcher, &perfCollector, clock);
        }

        bool Start() {
            if (!iocp.Start())
                return false;
            pingManager.PingStart();
            perfCollector.Start();
            return true;
        }

        Core::INetworkSender* GetNetworkSender() {
            return &iocp;
        }

        Core::IPacketPoolManager* GetPacketPoolManager() {
            return &packetPoolManager;
        }

        bool CheckReady() const {
            if (clock == nullptr
                or !overlappedExPool.IsReady()
                or !clientContextPool.IsReady()
                or !packetPoolManager.IsReady()
                or !iocp.IsReady()
                or !netHandler.IsReady()
                or !pingManager.IsReady()
                or !sessionManager.IsReady()
                or !perfCollector.IsReady()
                or !ClientContext::IsReady()
                or !NetPacketFilter::IsReady()) {
                return false;
            }
            return true;
        }

        // True for a requested shutdown, false if the network reports a fatal error.
        bool WaitCloseSignal() {
            char* stopPath = nullptr;
            size_t stopLength = 0;
            _dupenv_s(&stopPath, &stopLength, "MMORPG_STOP_FILE");
            std::unique_ptr<char, decltype(&std::free)> stopFile(stopPath, &std::free);
            std::unique_lock<std::mutex> lock(mutex);
            while (true) {
                if (fatalError.load(std::memory_order_relaxed)) {
                    Core::errorLogger->LogError("Initializer", "Fatal error Occured", {{"func", __func__}});
                    return false;
                }

                // 실제 서버에서는 종료 신호 받아서 종료 처리
                if (_kbhit()) {
                    char ch = _getch();
                    if (ch == 'q' || ch == 'Q') {
                        Core::sysLogger->LogWarn("Initializer", "Close signal received", {{"func", __func__}});
                        return true;
                    }
                }
                // Optional local launcher signal; normal console q remains available.
                if (stopFile && *stopFile != '\0') {
                    std::error_code error;
                    if (std::filesystem::exists(stopFile.get(), error)) {
                        Core::sysLogger->LogWarn("Initializer", "Local launcher close signal received", {{"func", __func__}});
                        return true;
                    }
                }
                cv.wait_for(lock, std::chrono::milliseconds(100));
            }
        }
    };
}
}

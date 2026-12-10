module;

#include <winsock2.h>
#include <conio.h>
#include <cstdlib>

module Net.Initializer;
import <condition_variable>;
import <mutex>;
import <atomic>;
import <filesystem>;
import <memory>;
import <chrono>;

import Net.IOCP.Overlapped.Pool;
import Net.IOCP.Handler;
import Net.IOCP;
import Net.ClientContext;
import Net.ClientContext.Pool;
import Net.PacketPool;
import Net.PacketFilter;
import Net.IOCP.IAbortSocket;
import Net.Session.Ping;
import Net.Session;
import Net.PerfCollector;
import Net.Config;
import Core.LoggerGlobal;

namespace Net {
    struct Initializer::Components {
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
    };

    Initializer::Initializer() : m(std::make_unique<Components>()) {
    }

    Initializer::~Initializer() {
        StopProducers();
        FinishShutdown();
    }

    void Initializer::Initialize(Core::ICachedClock* clock) {
        auto& c = *m;
        c.clock = clock;
        c.clientContextPool.Initialize();
        ClientContext::Initialize(&c.overlappedExPool, &c.sessionManager);
        c.sessionManager.Initialize(&c.clientContextPool, c.clock);
        c.netHandler.Initialize(&c.sessionManager, &c.iocp);
        c.perfCollector.Initialize(&c.sessionManager, &c.packetPoolManager, &c.overlappedExPool, &c.clientContextPool);
    }

    void Initializer::StopProducers() {
        auto& c = *m;
        c.pingManager.StopPing();
        c.iocp.StopReceive();
        c.perfCollector.Stop();
    }

    void Initializer::FinishShutdown() {
        m->iocp.CleanUp();
    }

    void Initializer::InjectDependencies(Core::IPacketDispatcher* packetDispatcher, Core::IPingPacketWriter* pingPacketWriter) {
        auto& c = *m;
        c.iocp.Initialize(&c.overlappedExPool, &c.netHandler, &c.sessionManager, &c.sessionManager, &c.fatalError, &c.cv, &c.perfCollector);
        c.pingManager.Initialize(static_cast<IAbortSocket*>(&c.iocp), &c.sessionManager,
            static_cast<Core::INetworkSender*>(&c.iocp), c.clock, pingPacketWriter);
        NetPacketFilter::Initialize(packetDispatcher, &c.perfCollector, c.clock);
    }

    bool Initializer::Start() {
        auto& c = *m;
        if (!c.iocp.Start())
            return false;
        c.pingManager.PingStart();
        c.perfCollector.Start();
        return true;
    }

    Core::INetworkSender* Initializer::GetNetworkSender() {
        return &m->iocp;
    }

    Core::IPacketPoolManager* Initializer::GetPacketPoolManager() {
        return &m->packetPoolManager;
    }

    bool Initializer::CheckReady() const {
        const auto& c = *m;
        if (c.clock == nullptr
            or !c.overlappedExPool.IsReady()
            or !c.clientContextPool.IsReady()
            or !c.packetPoolManager.IsReady()
            or !c.iocp.IsReady()
            or !c.netHandler.IsReady()
            or !c.pingManager.IsReady()
            or !c.sessionManager.IsReady()
            or !c.perfCollector.IsReady()
            or !ClientContext::IsReady()
            or !NetPacketFilter::IsReady()) {
            return false;
        }
        return true;
    }

    bool Initializer::WaitCloseSignal() {
        auto& c = *m;
        char* stopPath = nullptr;
        size_t stopLength = 0;
        _dupenv_s(&stopPath, &stopLength, "MMORPG_STOP_FILE");
        std::unique_ptr<char, decltype(&std::free)> stopFile(stopPath, &std::free);
        std::unique_lock<std::mutex> lock(c.mutex);
        while (true) {
            if (c.fatalError.load(std::memory_order_relaxed)) {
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
            c.cv.wait_for(lock, std::chrono::milliseconds(100));
        }
    }
}

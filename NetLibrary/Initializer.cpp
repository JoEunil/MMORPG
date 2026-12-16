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
import Net.Session.SocketPool;
import Net.PerfCollector;
import Core.LoggerGlobal;

namespace Net {
    // 제약: 선언 순서가 생성 순서이고, 소멸은 그 역순이다.
    //       자원을 빌려주는 풀(packetPool → overlapped → socketPool → contextPool)과 인터페이스로 넘기는 멤버(중계 객체, sessionManager, perfCollector, iocp)는 받는 멤버보다 먼저 선언한다.
    struct Initializer::Components {
        PacketDispatcherRelay dispatcherRelay;
        PingPacketWriterRelay pingWriterRelay;
        PacketPoolManager packetPoolManager;
        OverlappedExPool overlappedExPool;
        SessionSocketPool sessionSocketPool;
        SessionManager sessionManager;
        NetPerfCollector perfCollector;
        NetPacketFilter packetFilter;
        ClientContextPool clientContextPool;
        std::atomic<bool> fatalError = false;
        std::condition_variable cv;
        std::mutex mutex;
        IOCP iocp;
        NetHandler netHandler;
        PingManager pingManager;

        explicit Components(Core::ICachedClock& clock)
            : sessionManager(clientContextPool, sessionSocketPool, clock)
            , perfCollector(sessionManager, packetPoolManager, overlappedExPool, clientContextPool)
            , packetFilter(dispatcherRelay, perfCollector, clock)
            , clientContextPool(packetFilter, overlappedExPool, sessionManager)
            , iocp(overlappedExPool, netHandler, sessionManager, sessionSocketPool, fatalError, cv, perfCollector)
            , netHandler(sessionManager, iocp)
            , pingManager(iocp, sessionManager, iocp, clock, pingWriterRelay) {
        }
    };

    Initializer::Initializer(Core::ICachedClock& clock) : m(std::make_unique<Components>(clock)) {
    }

    Initializer::~Initializer() {
        StopProducers();
        FinishShutdown();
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
        c.dispatcherRelay.Bind(packetDispatcher);
        c.pingWriterRelay.Bind(pingPacketWriter);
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
        return c.dispatcherRelay.IsBound() and c.pingWriterRelay.IsBound();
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

            if (_kbhit()) {
                char ch = _getch();
                if (ch == 'q' || ch == 'Q') {
                    Core::sysLogger->LogWarn("Initializer", "Close signal received", {{"func", __func__}});
                    return true;
                }
            }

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

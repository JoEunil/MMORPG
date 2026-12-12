module;

#include <cstdint>

export module Net.PerfCollector;
import <stop_token>;
import <thread>;
import <atomic>;
import <array>;
import <new>;
import <chrono>;
import <sstream>;
import Net.Initializer;
import Net.Session;
import Net.PacketPool;
import Net.IOCP.Overlapped.Pool;
import Net.ClientContext.Pool;
import Net.Config;
import Core.LoggerGlobal;
import Core.Interface.IPacketPoolManager;

export namespace Net {
    struct alignas(std::hardware_destructive_interference_size) PaddedAtomicU64 {
        std::atomic<uint64_t> v;
    };

    class NetPerfCollector {
        std::array<PaddedAtomicU64, IOCP_THREADPOOL_SIZE> m_recvCount{};
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> jitter;
        char padding[std::hardware_destructive_interference_size - sizeof(uint64_t)];
        SessionManager* sessionManager = nullptr;
        PacketPoolManager* packetPoolManager = nullptr;
        OverlappedExPool* overlappedPool = nullptr;
        ClientContextPool* contextPool = nullptr;
        std::jthread m_thread;

        void Initialize(SessionManager* s, PacketPoolManager* p, OverlappedExPool* o, ClientContextPool* c) {
            sessionManager = s;
            packetPoolManager = p;
            overlappedPool = o;
            contextPool = c;
        }
        bool IsReady() const {
            if (sessionManager == nullptr) {
                Core::sysLogger->LogError("NetPerfCollector", "sessionManager not initialized", {{"func", __func__}});
                return false;
            }
            if (packetPoolManager == nullptr) {
                Core::sysLogger->LogError("NetPerfCollector", "packetPool not initialized", {{"func", __func__}});
                return false;
            }
            if (overlappedPool == nullptr) {
                Core::sysLogger->LogError("NetPerfCollector", "overlappedPool not initialized", {{"func", __func__}});
                return false;
            }
            if (contextPool == nullptr) {
                Core::sysLogger->LogError("NetPerfCollector", "contextPool not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;
    public:
        void Start() {
            m_thread = std::jthread([this](std::stop_token stop) { ThreadFunc(stop); });
        }
        void Stop() {
            m_thread.request_stop();
            if (m_thread.joinable())
                m_thread.join();
            Core::sysLogger->LogInfo("NetPerfCollector", "Net perf collector thread stopped", {{"func", __func__}});
        }
        void ThreadFunc(std::stop_token stop) {
            auto tid = std::this_thread::get_id();
            std::stringstream ss;
            ss << tid;
            Core::sysLogger->LogInfo("NetPerfCollector", "Net perf collector thread started", {{"func", __func__}, {"threadID", ss.str()}});
            while (!stop.stop_requested())
            {
                Flush();
                std::this_thread::sleep_for(std::chrono::seconds(1));
            }
        }

        void Flush() {
            auto connection = sessionManager->GetConnectionCnt();
            auto pPool = packetPoolManager->GetPoolSize(Core::PacketPoolType::Normal);
            auto bPool = packetPoolManager->GetPoolSize(Core::PacketPoolType::Big);
            auto gPool = packetPoolManager->GetPoolSize(Core::PacketPoolType::Giant);
            auto oPool = overlappedPool->GetPoolSize();
            auto cPool = contextPool->GetContextPoolSize();
            auto flush = contextPool->GetFlushQueueSize();
            auto jit = jitter.load(std::memory_order_relaxed);
            jitter.store(0, std::memory_order_relaxed);
            Core::perfLogger->LogInfo(
                "NetPerfCollector",
                "perf log per sec",
                {{"func", __func__}, {"connection", connection},
                {"packetPool", pPool},
                {"bigPacketPool", bPool},
                {"giantPacketPool", gPool},
                {"overlappedPool", oPool},
                {"contextPool", cPool},
                {"flushQueue", flush},
                {"jitter", jit
            }});
            for (int i = 0; i < IOCP_THREADPOOL_SIZE; i++)
            {
                Core::perfLogger->LogInfo("NetPerfCollector", "iocp worker log per sec", {{"func", __func__}, {"index", i}, {"recv", m_recvCount[i].v.load(std::memory_order_relaxed)}});
                m_recvCount[i].v.store(0, std::memory_order_relaxed);
            }
            Core::perfLogger->Flush();
        }

        void AddRecvCnt(int index) {
            if (index >= IOCP_THREADPOOL_SIZE) {
                Core::errorLogger->LogInfo("NetPerfCollector", "AddRecvCnt index out of bound", {{"func", __func__}, {"index", index}});
                return;
            }
            m_recvCount[index].v.fetch_add(1, std::memory_order_relaxed);
        }
        void AddJitterCnt() {
            jitter.fetch_add(1, std::memory_order_relaxed);
        }
    };

}

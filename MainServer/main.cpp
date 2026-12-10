#ifdef _DEBUG
#define _CRTDBG_MAP_ALLOC
#endif
#include <cstdlib>
#ifdef _DEBUG
#include <crtdbg.h>
#endif

#include <winsock2.h>
#include <Windows.h>


#include <External/spdlog/spdlog.h>

#include <event2/event.h>
#include <mysqlconn/include/mysql/jdbc.h>

import <memory>;
import <iostream>;
import <filesystem>;
import <format>;
import <stdexcept>;

import Net.Initializer;
import Core.Initializer;
import Core.Cache.DurableLogger;
import Core.Cache.MessagePool;
import Core.Cache.MessageWriter;
import Core.Data.ItemData;
import Core.Data.GrowthData;
import Core.Data.SkillData;
import Core.Data.HuntingZone;
import Cache.Initializer;
import Core.LoggerGlobal;
import External.Logger;
import External.Logger.JsonFormatter;
import External.SessionAuth;
import External.CachedClock;
import Core.Cache.CacheConfig;
import Core.Data.MonsterData;
import Cache.Config;
import MainServer.IntegrationTestBazaar;
import MainServer.IntegrationTestCache;
import MainServer.CacheDurabilityTest;

namespace {
    struct ServerRunResult {
        int exitCode;
        bool normalShutdown = false;
    };
}

static ServerRunResult RunServer(const char* executablePath) {
    try {
        const auto dataDirectory = std::filesystem::absolute(executablePath).parent_path() / "Data";
        Data::InitializeItemData(dataDirectory / "Items");
        Data::InitializeGrowthData(dataDirectory / "Growth/Growth.csv");
        Data::InitializeSkillData(dataDirectory / "Skills");
        Data::InitializeMonsterData(dataDirectory / "Monsters");
        Data::InitializeHuntingData(dataDirectory / "Monsters");
    }
    catch (const std::exception& error) {
        std::cerr << "Game data load failed: " << error.what() << '\n';
        return {EXIT_FAILURE};
    }
    // Redis, the DB pools, and the integration modes also use Winsock.
    Net::Initializer::Winsock winsock;
    if (const int error = winsock.GetStartupError(); error != 0) {
        std::cerr << "WSAStartup failed: " << error << '\n';
        return {EXIT_FAILURE};
    }

    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    std::cout << " 서버 시작" << std::endl;
    External::Logger::Initialize();
    const auto logFormatter = std::make_shared<External::JsonUtility>();

    Core::sysLogger = std::make_unique<External::Logger>(logFormatter);
    Core::sysLogger->CreateSink("system");
    Core::gameLogger = std::make_unique<External::Logger>(logFormatter);
    Core::gameLogger->CreateSink("game");
    Core::errorLogger = std::make_unique<External::Logger>(logFormatter);
    Core::errorLogger->CreateSink("error");
    Core::perfLogger = std::make_unique<External::Logger>(logFormatter);
    Core::perfLogger->CreateSink("perf");
    bool testBazaar = !Cache::GetEnvVar("TEST_BAZAAR").empty();
    bool testCache = !Cache::GetEnvVar("TEST_CACHE").empty();
    bool testDurable = !Cache::GetEnvVar("TEST_CACHE_DURABLE").empty();
    if (testBazaar || testCache || testDurable) {
        int result = EXIT_FAILURE;
        try {
            if (testBazaar) {
                Test::RunAll();
                result = EXIT_SUCCESS;
            }
            else if (testCache) {
                result = Cache::RunAllCacheTests();
            }
            else {
                result = Cache::RunCacheDurabilityTest();
            }
        }
        catch (const sql::SQLException& e) {
            std::cerr << std::format("SQLException: {} (code: {}, state: {})\n", e.what(), e.getErrorCode(), e.getSQLState());
        }
        catch (const std::exception& e) {
            std::cerr << e.what() << std::endl;
        }
        catch (...) {
            std::cerr << "Unknown integration test exception\n";
        }
        Core::sysLogger.reset();
        Core::gameLogger.reset();
        Core::errorLogger.reset();
        Core::perfLogger.reset();
        spdlog::shutdown();
        return {result};
    }
    int result = EXIT_SUCCESS;
    bool requestedShutdown = false;
    try {
        External::CachedClock clock;
        External::SessionAuth auth;
        auth.Initialize();

        Core::DurableLogger durableLogger;
        // 복구 로그를 열지 못하면 cache.CheckReady()가 실패해 서버가 뜨지 않는다.
        const bool durableLogReady = durableLogger.Initialize();
        Core::MessagePool<Cache::MSGPOOL_SIZE, Cache::MESSAGE_LEN> cacheMessagePool;
        Core::MessageWriter cacheResponseWriter;
        Net::Initializer net;
        Core::Initializer core;
        Cache::Initializer cache;
        // Preserve the same shutdown order on normal exit and exception unwinding.
        struct Shutdown {
            External::SessionAuth& auth;
            Core::Initializer& core;
            Net::Initializer& net;
            Cache::Initializer& cache;
            bool stopped = false;
            void Run() {
                if (stopped) return;
                net.StopProducers();
                auth.Stop();
                core.StopProducers();
                core.FinishShutdown();
                net.FinishShutdown();
                cache.Shutdown();
                stopped = true;
            }
            ~Shutdown() { Run(); }
        } shutdown{
            .auth = auth,
            .core = core,
            .net = net,
            .cache = cache
        };

        cache.Initialize(&clock);
        core.Initialize();
        net.Initialize(&clock);

        core.InjectDependencies1(net.GetNetworkSender(), net.GetPacketPoolManager());
        cache.InjectDependencies(core.GetMessageQueue(), cacheMessagePool, cacheResponseWriter, durableLogReady ? &durableLogger : nullptr);
        core.InjectDependencies2(net.GetNetworkSender(), &auth, cache.GetMessageQueue(), cache.GetProfileCache(), cache.GetInventoryOperations());
        net.InjectDependencies(core.GetPacketDispatcher(), core.GetPingPacketWriter());

        if (net.CheckReady() && core.CheckReady() && cache.CheckReady()) {
            cache.Start();
            core.Start();
            if (!net.Start())
                throw std::runtime_error("Network startup failed");
            std::cout << "서버 준비 완료" << std::endl;
            requestedShutdown = net.WaitCloseSignal();
        }
        else {
            result = EXIT_FAILURE;
            if (!net.CheckReady())
                std::cout << "net 체크 실패" << std::endl;
            if (!core.CheckReady())
                std::cout << "core 체크 실패" << std::endl;
            if (!cache.CheckReady())
                std::cout << "cache 체크 실패" << std::endl;
        }
        std::cout << "서버 종료" << std::endl;
        Core::sysLogger->LogInfo("MainServer", "server stop", {{"func", "main"}});
        // === Graceful shutdown ===
        // 자원 소유/의존 순서에 맞춰 정리한다. 특히 종료 시점의 캐릭터 상태는
        // sessionManager.CleanUp()(core.CleanUp2) 에서 cache 큐로 enqueue → cache.CleanUp()의
        // recvMQ drain → dbWorker drain 경로로 유실 없이 DB에 기록된다.
        // 각 Stop()/CleanUp()은 idempotent(running.exchange) + 로거 null-safe 이며,
        // DB 워커는 큐를 drain한 뒤 종료한다. 상세: GracefulShutdown.md
        shutdown.Run();
    }
    catch (const std::exception& e) {
        std::cerr << "Standard exception: " << e.what() << std::endl;
        Core::errorLogger->LogError("MainServer", std::format("exception: {}", e.what()), {{"func", "main"}});
        result = EXIT_FAILURE;
    }
    catch (...) {
        std::cerr << "Unknown exception caught in main()" << std::endl;
        Core::errorLogger->LogError("MainServer", std::format("undefined excetion"), {{"func", "main"}});
        result = EXIT_FAILURE;
    }

    Core::sysLogger.reset();
    Core::gameLogger.reset();
    Core::errorLogger.reset();
    Core::perfLogger.reset();
    spdlog::shutdown();
    return {result, requestedShutdown && result == EXIT_SUCCESS};
}

int main(int, char* argv[]) {
    const auto result = RunServer(argv[0]);

#ifdef _DEBUG
    // SessionAuth has stopped; release libevent's global locks before the CRT scans.
    libevent_global_shutdown();
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _RPT0(_CRT_WARN, result.normalShutdown ? "[MainServer] Normal shutdown complete.\n"
        : "[MainServer] Exited outside normal server shutdown.\n");
    const int flags = _CrtSetDbgFlag(_CRTDBG_REPORT_FLAG);
    _CrtSetDbgFlag(flags | _CRTDBG_LEAK_CHECK_DF);
#endif

    return result.exitCode;
}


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
import <optional>;
import <filesystem>;
import <format>;
import <new>;
import <stdexcept>;

import Net.Initializer;
import Core.Initializer;
import Core.Cache.DurableLogger;
import Core.Cache.Message.Pool;
import Core.Cache.Message.Writer;
import Core.Data;
import Cache.Initializer;
import Core.LoggerGlobal;
import External.Logger;
import External.Logger.JsonFormatter;
import External.SessionAuth;
import External.CachedClock;
import External.Config;
import Cache.Config;
import Cache.TestSupport;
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
    std::optional<Data::GameData> loadedData;
    try {
        const auto dataDirectory = std::filesystem::absolute(executablePath).parent_path() / "Data";
        loadedData.emplace(dataDirectory);
    }
    catch (const std::exception& error) {
        std::cerr << "Game data load failed: " << error.what() << '\n';
        return {EXIT_FAILURE};
    }
    const auto& data = *loadedData;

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
#ifndef _DEBUG
            if ((testBazaar || testDurable) && (!Cache::GetEnvVar("CRASH_POINT").empty() || !Cache::GetEnvVar("CRASH_VERIFY").empty()))
                throw std::runtime_error("Crash recovery tests require a Debug build");
#endif
            if (testBazaar) {
                Test::RunAll(data.items);
                result = EXIT_SUCCESS;
            }
            else if (testCache) {
                result = Cache::RunAllCacheTests(data.items);
            }
            else {
                result = Cache::RunCacheDurabilityTest(data.items);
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
        External::SessionAuth auth(External::REDIS_AUTH_HOST, External::REDIS_AUTH_PORT);

        Core::DurableLogger durableLogger;
        const bool durableLogReady = durableLogger.Initialize();
        Core::MessagePool<Cache::MSGPOOL_SIZE, Cache::MESSAGE_LEN> cacheMessagePool;
        Core::MessageWriter cacheResponseWriter;
        // 제약: Core는 Net·Cache를 직접 참조하고 소멸자에서도 종료 함수를 다시 호출하므로 Net·Cache보다 먼저 소멸해야 한다.
        //       Net·Cache는 Core를 중계 객체로만 참조하며, Shutdown 이후에는 호출하지 않는다.
        Net::Initializer net(clock);
        Cache::Initializer cache(clock, cacheMessagePool, cacheResponseWriter, data.items, durableLogReady ? &durableLogger : nullptr);
        Core::Initializer core(*net.GetNetworkSender(), *net.GetPacketPoolManager(), auth,
            *cache.GetMessageQueue(), data, cache.GetProfileCache(), cache.GetInventoryOperations());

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

        cache.InjectDependencies(core.GetMessageQueue());
        net.InjectDependencies(core.GetPacketDispatcher(), core.GetPingPacketWriter());

        if (net.CheckReady() && cache.CheckReady()) {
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
            if (!cache.CheckReady())
                std::cout << "cache 체크 실패" << std::endl;
        }
        std::cout << "서버 종료" << std::endl;
        Core::sysLogger->LogInfo("MainServer", "server stop", {{"func", "main"}});
        // 제약: Core가 남은 캐릭터의 저장을 요청한 뒤 Cache 큐와 DB 워커를 종료한다.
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
    // 정책: 할당에 실패하면 bad_alloc을 던지지 않고, 어느 스레드든 그 위치에서 abort해 덤프를 남긴다.
    std::set_new_handler([] { std::abort(); });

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


module;
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <string>

export module Cache.Config;

export namespace Cache {
    inline std::string GetEnvVar(const char* name) {
#ifdef _MSC_VER
        char* buf = nullptr;
        size_t len = 0;
        if (_dupenv_s(&buf, &len, name) != 0 || buf == nullptr)
            return {};
        std::string value(buf);
        std::free(buf);
        return value;
#else
        const char* v = std::getenv(name);
        return v ? std::string(v) : std::string();
#endif
    }

    // set CRASH_POINT=DELIVER  (배송 반영 후 flush 전 abort)
    // set CRASH_POINT=CLAIM    (인벤토리 flush 후 outbox CLAIM 전 abort)
    inline void CrashPoint(const char* name) {
        static const std::string target = GetEnvVar("CRASH_POINT");
        if (!target.empty() && target == name) {
            std::printf("[CRASH_POINT] %s - abort\n", name);
            std::fflush(stdout);
            std::abort();
        }
    }

    inline constexpr uint8_t FLUSH_THREADPOOL_SIZE = 2;
    //inline constexpr size_t MAX_CACHE_SIZE = 2; // unit test
    inline constexpr size_t MAX_CACHE_SIZE = 1024;
    inline constexpr uint16_t SHARD_SIZE = 16;
    inline constexpr uint16_t SHARD_SIZE_MASK = SHARD_SIZE - 1;

    inline constexpr uint16_t MSGPOOL_SIZE = 10000;
    inline constexpr uint16_t MESSAGE_LEN = 2048;

    inline constexpr uint16_t THREADPOOL_SIZE = 100; 

    inline constexpr uint16_t MAX_CHARACTER_CNT = 10;
    inline constexpr uint16_t MAX_INVENTORY = 10;

    inline constexpr uint8_t MQ_THREADPOOL_SIZE = 3;

    inline constexpr size_t MQ_SIZE = 8192;
    inline constexpr size_t MQ_DEFER_SIZE = 2048;
    inline constexpr size_t FLUSH_QUEUE_SIZE = 4096;
    inline constexpr std::chrono::milliseconds DEFAULT_WAL_FSYNC_INTERVAL{ 20 };
    

    static_assert(std::has_single_bit(SHARD_SIZE), "(cache)SHARD_SIZE must be a power of two");
    static_assert(std::has_single_bit(MQ_SIZE), "(cache) MQ_SIZE must be a power of two");
    static_assert(std::has_single_bit(MQ_DEFER_SIZE), "(cache) MQ_DEFER_SIZE must be a power of two");
    static_assert(std::has_single_bit(FLUSH_QUEUE_SIZE), "(cache) FLUSH_QUEUE_SIZE must be a power of two");
}

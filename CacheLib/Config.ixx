module;
#include <cstddef>
#include <cstdint>

export module Cache.Config;
import <bit>;
import <chrono>;

export namespace Cache {
    inline constexpr uint8_t FLUSH_THREADPOOL_SIZE = 2;
    inline constexpr size_t MAX_CACHE_SIZE = 1024; // 샤드별 LRU evict 기준
    // 근거: 샤드 락 안에서 도는 정리 루프의 길이를 제한하면서, 기록 중인 항목이 몇 개 이어져도 그 앞을 볼 수 있는 크기.
    inline constexpr size_t EVICT_SCAN_LIMIT = 8;
    inline constexpr uint8_t FLUSH_ROLLBACK_LIMIT = 3; // 연속 롤백 횟수
    inline constexpr uint16_t SHARD_SIZE = 16;
    inline constexpr uint16_t SHARD_SIZE_MASK = SHARD_SIZE - 1;

    inline constexpr uint16_t MSGPOOL_SIZE = 10000;
    inline constexpr uint16_t MESSAGE_LEN = 2048;

    inline constexpr uint8_t MQ_THREADPOOL_SIZE = 3;

    inline constexpr size_t MQ_SIZE = 8192;
    inline constexpr size_t MQ_DEFER_SIZE = 2048;
    inline constexpr size_t FLUSH_QUEUE_SIZE = 4096;
    // 근거: WAL 벤치마크 결과로 20ms 주기 설정.
    inline constexpr std::chrono::milliseconds DEFAULT_WAL_FSYNC_INTERVAL{ 20 };

    static_assert(std::has_single_bit(SHARD_SIZE), "(cache)SHARD_SIZE must be a power of two");
}

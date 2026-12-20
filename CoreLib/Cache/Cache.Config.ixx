module;
#include <cstddef>
#include <cstdint>

export module Core.Cache.Config;

export namespace Core {
    inline constexpr uint16_t MSGPOOL_SIZE = 100;
    inline constexpr uint16_t MESSAGE_LEN = 2048;
    inline constexpr uint16_t MQ_THREADPOOL_SIZE = 2; // Cache 응답을 처리하는 스레드 수
    inline constexpr std::size_t MQ_SIZE = 256;
}

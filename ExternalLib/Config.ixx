module;
#include <cstdint>

export module External.Config;

export namespace External {
    inline constexpr uint16_t LOG_Q_SIZE = 8192;
    inline constexpr uint8_t LOG_THREAD_SIZE = 1;

    inline constexpr const char* REDIS_AUTH_HOST = "127.0.0.1";
    inline constexpr uint16_t REDIS_AUTH_PORT = 6379;
}

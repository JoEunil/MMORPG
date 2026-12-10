module;
#include <cstddef>
#include <cstdint>

export module Core.Interface.IDurableLog;

export namespace Core {
    enum class DurableLogType : uint16_t {
        CacheMessage = 1
    };

    class IDurableLog {
    public:
        virtual ~IDurableLog() = default;
        // 성공은 append 성공이다. 디스크 flush는 로거가 약 20ms 안에 비동기로 한다.
        // 재시작 후 자동으로 다시 반영하지 않는다.
        virtual bool Write(DurableLogType type, const std::byte* payload, size_t length) noexcept = 0;
    };
}

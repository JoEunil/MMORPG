module;
#include <cstdint>

export module Core.Interface.ICachedClock;

export namespace Core {
    class ICachedClock {
    public:
        virtual ~ICachedClock() = default;
        // 경과 시간 계산용으로 캐시한 steady_clock 밀리초다. 실제 시각이 아니다.
        virtual uint64_t GetTimeMS() const = 0;
    };
}

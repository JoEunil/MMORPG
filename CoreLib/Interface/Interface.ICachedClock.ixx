module;
#include <cstdint>

export module Core.Interface.ICachedClock;

export namespace Core {
    class ICachedClock {
    public:
        virtual ~ICachedClock() = default;
        // Cached steady_clock milliseconds for elapsed time, not wall-clock timestamps.
        virtual uint64_t GetTimeMS() const = 0;
    };
}

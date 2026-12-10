module;
#include <cstdint>

export module Core.World.Session.Manager.ICheatReporter;
import <chrono>;

export namespace Core {
    class ICheatReporter {
    public:
        virtual ~ICheatReporter() = default;
        virtual void Cheat(uint64_t sessionID, uint16_t cheat, std::chrono::steady_clock::time_point time) = 0;
    };
}

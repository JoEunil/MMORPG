module;
#include <cstdint>

export module Core.Interface.IProfileCache;

import Core.Interface.ProfileEntry;

export namespace Core {
    // 읽기 전용이다. 큐를 거치지 않고 호출한 스레드에서 바로 읽는다.
    class IProfileCache {
    public:
        virtual ~IProfileCache() = default;
        virtual uint16_t GetBatch(const uint32_t* profileIds, uint16_t count, ProfileEntry* out) = 0;
    };
}

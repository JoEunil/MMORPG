module;
#include <cstdint>

export module Core.World.Session.ZoneChangeResult;

export namespace Core {
    struct ZoneChangeResult {
        uint16_t zoneID = 0;
        uint64_t chatID = 0;
        uint32_t internalID = 0;
        float x = 0, y = 0;
        uint64_t generation = 0;
        uint64_t ownershipEpoch = 0;
    };
}

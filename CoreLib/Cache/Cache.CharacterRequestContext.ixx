module;
#include <cstdint>

export module Core.Cache.CharacterRequestContext;

export namespace Core {
    struct CharacterRequestContext {
        uint64_t sessionID = 0;
        uint64_t characterID = 0;
        uint32_t requestID = 0;
    };
}

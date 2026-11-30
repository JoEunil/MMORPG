#pragma once

#include <cstdint>
#include "../Storage/ZoneCharacterStorage.h"

namespace Core {
    struct ParryRequestBody;
    struct ParryResponseBody;

    class CharacterParryProcessor {
        ZoneCharacterStorage& characters;
        ZoneCells& cells;

    public:
        CharacterParryProcessor(ZoneCharacterStorage& storage, ZoneCells& zoneCells)
            : characters(storage), cells(zoneCells) {}

        ParryResponseBody Process(uint64_t sessionID, const ParryRequestBody& request);
    };
}

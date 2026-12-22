module;
#include <cstdint>

export module Core.World.Character.Parry;

import Core.World.Storage.Character;
import Core.Packet.Types;

export namespace Core {
    class CharacterParryProcessor {
    public:
        CharacterParryProcessor(ZoneCharacterStorage& storage, ZoneCells& zoneCells)
            : characters(storage), cells(zoneCells) {}

        ParryResponseBody Process(uint64_t sessionID, const ParryRequestBody& request);

    private:
        ZoneCharacterStorage& characters;
        ZoneCells& cells;
    };
}

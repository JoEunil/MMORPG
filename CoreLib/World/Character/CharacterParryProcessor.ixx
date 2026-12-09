module;
#include <cstdint>

export module Core.World.Character.CharacterParryProcessor;

export import Core.World.Storage.ZoneCharacterStorage;
import Core.Packet.PacketTypes;

export namespace Core {
    class CharacterParryProcessor {
        ZoneCharacterStorage& characters;
        ZoneCells& cells;

    public:
        CharacterParryProcessor(ZoneCharacterStorage& storage, ZoneCells& zoneCells)
            : characters(storage), cells(zoneCells) {}

        ParryResponseBody Process(uint64_t sessionID, const ParryRequestBody& request);
    };
}

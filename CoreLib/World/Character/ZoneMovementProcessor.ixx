module;
#include <cstdint>
#include <utility>
#include <vector>

export module Core.World.Character.ZoneMovementProcessor;

import Core.World.Cell;
import Core.World.Storage.ZoneCharacterStorage;

export namespace Core {
    class ZoneMovementProcessor {
        const ZoneArea& area;
        ZoneCharacterStorage& characters;
        std::vector<std::pair<uint64_t, uint16_t>>& cheatList;

    public:
        ZoneMovementProcessor(const ZoneArea& zoneArea, ZoneCharacterStorage& storage,
            std::vector<std::pair<uint64_t, uint16_t>>& cheats)
            : area(zoneArea), characters(storage), cheatList(cheats) {}

        void ReplenishMoveBudget();
        void Move(uint64_t sessionID, uint8_t dir, float x, float y);
        void RestoreMovement(uint64_t sessionID, float x, float y, uint8_t dir, float moveBudget, uint32_t dirtyBit);
    };
}

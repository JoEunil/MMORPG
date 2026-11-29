#pragma once

#include "ZoneState.h"

namespace Core {
    class ZoneState::ZoneMovementProcessor {
        ZoneState& zone;

    public:
        explicit ZoneMovementProcessor(ZoneState& state) : zone(state) {}

        void ReplenishMoveBudget();
        void Move(uint64_t sessionID, uint8_t dir, float x, float y);
        void RestoreMovement(uint64_t sessionID, float x, float y, uint8_t dir, float moveBudget, uint32_t dirtyBit);
    };
}

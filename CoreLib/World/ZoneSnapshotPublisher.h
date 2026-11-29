#pragma once

#include "ZoneState.h"

namespace Core {
    class ZoneState::ZoneSnapshotPublisher {
        ZoneState& zone;

        void UpdateSessionSnapshot();

    public:
        explicit ZoneSnapshotPublisher(ZoneState& state) : zone(state) {}

        bool EnqueueBootstrap(uint64_t sessionID, uint64_t ownershipEpoch, uint64_t bootstrapID);
        void DeltaSnapshot();
        void FullSnapshot();
        void DeltaSnapshotMonster();
        void FullSnapshotMonster();
        void ActionSnapshot();
    };
}

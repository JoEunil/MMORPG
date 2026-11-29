#include "pch.h"
#include "ZoneSnapshotPublisher.h"

namespace Core {
    bool ZoneState::EnqueueBootstrap(uint64_t sessionID, uint64_t ownershipEpoch, uint64_t bootstrapID) {
        return ZoneSnapshotPublisher(*this).EnqueueBootstrap(sessionID, ownershipEpoch, bootstrapID);
    }
    void ZoneState::DeltaSnapshot() { ZoneSnapshotPublisher(*this).DeltaSnapshot(); }
    void ZoneState::FullSnapshot() { ZoneSnapshotPublisher(*this).FullSnapshot(); }
    void ZoneState::DeltaSnapshotMonster() { ZoneSnapshotPublisher(*this).DeltaSnapshotMonster(); }
    void ZoneState::FullSnapshotMonster() { ZoneSnapshotPublisher(*this).FullSnapshotMonster(); }
    void ZoneState::ActionSnapshot() { ZoneSnapshotPublisher(*this).ActionSnapshot(); }
}

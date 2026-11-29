#include "pch.h"
#include "ZoneState.h"

namespace Core {
    bool ZoneState::EnqueueBootstrap(uint64_t sessionID, uint64_t ownershipEpoch, uint64_t bootstrapID) {
        return m_snapshots.EnqueueBootstrap(sessionID, ownershipEpoch, bootstrapID);
    }
    void ZoneState::DeltaSnapshot() { m_snapshots.DeltaSnapshot(); }
    void ZoneState::FullSnapshot() { m_snapshots.FullSnapshot(); }
    void ZoneState::DeltaSnapshotMonster() { m_snapshots.DeltaSnapshotMonster(); }
    void ZoneState::FullSnapshotMonster() { m_snapshots.FullSnapshotMonster(); }
    void ZoneState::ActionSnapshot() { m_snapshots.ActionSnapshot(); }
}

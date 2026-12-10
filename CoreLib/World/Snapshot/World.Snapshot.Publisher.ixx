module;
#include <cstdint>

export module Core.World.Snapshot.Publisher;
import <memory>;

import Core.World.Storage.Character;
import Core.World.Runtime.EventRouter.ISessionSnapshotReader;
import Core.LoggerGlobal;
import Core.World.Storage.Monster;
import Core.World.Character.Lifecycle;
import Core.World.Snapshot.CharacterDelta;
import Core.World.Snapshot.MonsterDelta;
import Core.World.Snapshot.BroadcastThreadPool;
import Core.Packet.Writer;
import Core.PerfCollector;
import Base.TripleBuffer;
import Core.Data.Monster;
import Core.World.Cell;
export import :Builder;

export namespace Core {
    class ZoneSnapshotPublisher {
        ZoneCells& cells;
        ZoneCharacterStorage& characters;
        ZoneMonsterStorage& monsterStorage;
        CharacterDeltaTracker& characterDeltas;
        MonsterDeltaTracker& monsterDeltas;
        const CharacterLifecycle& lifecycle;
        const uint16_t zoneID;
        uint64_t deltaTickCounter = 0;
        Base::TripleBuffer<SessionSnapshot> tripleBuffer;
        SessionSnapshot* sessionSnapshotWriter = nullptr;
        inline static BroadcastThreadPool* broadcast = nullptr;
        inline static PacketWriter* writer = nullptr;
        inline static CorePerfCollector* perfCollector = nullptr;

        void UpdateSessionSnapshot();

    public:
        ZoneSnapshotPublisher(ZoneCells& zoneCells, ZoneCharacterStorage& characterStorage, ZoneMonsterStorage& monsters,
            CharacterDeltaTracker& characterTracker, MonsterDeltaTracker& monsterTracker, const CharacterLifecycle& characterLifecycle, uint16_t id)
            : cells(zoneCells), characters(characterStorage), monsterStorage(monsters), characterDeltas(characterTracker), monsterDeltas(monsterTracker),
              lifecycle(characterLifecycle), zoneID(id) {
            const auto allocateSnapshot = [] {
                auto snapshot = std::make_unique<SessionSnapshot>(CELLS_X * CELLS_Y);
                for (auto& cell : *snapshot)
                    cell.reserve(CELL_CAPACITY);
                return snapshot;
            };
            auto back1 = allocateSnapshot();
            auto back2 = allocateSnapshot();
            sessionSnapshotWriter = allocateSnapshot().release();
            tripleBuffer.Init(back1.release(), back2.release());
        }
        ZoneSnapshotPublisher(const ZoneSnapshotPublisher&) = delete;
        ZoneSnapshotPublisher& operator=(const ZoneSnapshotPublisher&) = delete;
        ZoneSnapshotPublisher(ZoneSnapshotPublisher&&) = delete;
        ZoneSnapshotPublisher& operator=(ZoneSnapshotPublisher&&) = delete;
        ~ZoneSnapshotPublisher() { delete sessionSnapshotWriter; }
        static void Initialize(BroadcastThreadPool* pool, PacketWriter* packetWriter, CorePerfCollector* collector) {
            broadcast = pool;
            writer = packetWriter;
            perfCollector = collector;
        }
        static bool IsReady() {
            if (broadcast == nullptr) {
                sysLogger->LogError("ZoneSnapshotPublisher", "broadcast not initialized", {{"func", __func__}});
                return false;
            }
            if (writer == nullptr) {
                sysLogger->LogError("ZoneSnapshotPublisher", "writer not initialized", {{"func", __func__}});
                return false;
            }
            if (perfCollector == nullptr) {
                sysLogger->LogError("ZoneSnapshotPublisher", "perfCollector not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        SessionSnapshotView ReadSessionSnapshot() { return tripleBuffer.Read(); }

        bool EnqueueBootstrap(uint64_t sessionID, uint64_t ownershipEpoch, uint64_t bootstrapID);
        void DeltaSnapshot();
        void FullSnapshot();
        void DeltaSnapshotMonster();
        void FullSnapshotMonster();
        void ActionSnapshot();
    };
}

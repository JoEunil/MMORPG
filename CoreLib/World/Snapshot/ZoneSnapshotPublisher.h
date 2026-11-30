#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <new>
#include "../Storage/ZoneCharacterStorage.h"
#include "../Interface/ISessionSnapshotReader.h"
#include "../../LoggerGlobal.h"

namespace Core {
    class ZoneMonsterStorage;
    class CharacterLifecycle;
    class CharacterDeltaTracker;
    class MonsterDeltaTracker;
    class BroadcastThreadPool;
    class PacketWriter;
    class CorePerfCollector;

    class ZoneSnapshotPublisher {
        ZoneCells& cells;
        ZoneCharacterStorage& characters;
        ZoneMonsterStorage& monsterStorage;
        CharacterDeltaTracker& characterDeltas;
        MonsterDeltaTracker& monsterDeltas;
        const CharacterLifecycle& lifecycle;
        const uint16_t zoneID;
        uint64_t deltaTickCounter = 0;
        alignas(std::hardware_destructive_interference_size) std::atomic<uint32_t> userCnt{0};
        char padding[std::hardware_destructive_interference_size - sizeof(uint32_t)];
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
                sysLogger->LogError("zone state", "broadcast not initialized");
                return false;
            }
            if (writer == nullptr) {
                sysLogger->LogError("zone state", "writer not initialized");
                return false;
            }
            if (perfCollector == nullptr) {
                sysLogger->LogError("zone state", "perfCollector not initialized");
                return false;
            }
            return true;
        }
        SessionSnapshotView ReadSessionSnapshot() { return tripleBuffer.Read(); }
        uint32_t GetUserCnt() const { return userCnt.load(std::memory_order_relaxed); }

        bool EnqueueBootstrap(uint64_t sessionID, uint64_t ownershipEpoch, uint64_t bootstrapID);
        void DeltaSnapshot();
        void FullSnapshot();
        void DeltaSnapshotMonster();
        void FullSnapshotMonster();
        void ActionSnapshot();
    };
}

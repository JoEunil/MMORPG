#pragma once
#include <cstddef>

#include <atomic>
#include <array>
#include <memory>
#include <thread>
#include <vector>

#include <BaseLib/BlockingQueue.h>
#include "../../LoggerGlobal.h"
#include "../WorldConfig.h"
#include "../Cell.h"

namespace Core {
    class INetworkSender;
    class IPacket;
    class ISessionSnapshotReader;
    class CorePerfCollector;
    class PacketWriter;
    class BroadcastThreadPool {
        struct BroadcastWork {
            std::vector<std::shared_ptr<IPacket>> headers;
            std::vector<std::shared_ptr<IPacket>> chunks;
            // Cell lifecycle records stay with their source Cell; the client reconciles Add/Remove per packet.
            bool directCells = false;
            std::array<std::shared_ptr<IPacket>, CELLS_X * CELLS_Y * (CELLS_X * CELLS_Y + 1)> cellHeaders;
            std::array<std::shared_ptr<IPacket>, CELLS_X * CELLS_Y> cellChunks;
            std::array<std::shared_ptr<IPacket>, CELLS_X * CELLS_Y> entryChunks, exitChunks;
            std::array<uint16_t, CELLS_X * CELLS_Y * (CELLS_X * CELLS_Y + 1)> recipientCells{}, previousCells{};
            std::array<uint64_t, MAX_ZONE_CAPACITY> recipientSessions;
            std::array<uint16_t, CELLS_X * CELLS_Y * (CELLS_X * CELLS_Y + 1) + 1> recipientOffsets{};
            uint16_t cellBatchCount = 0;
            uint16_t zoneID = 0;
            uint64_t targetSessionID = 0;
        };
        using BroadcastWorkPtr = std::unique_ptr<BroadcastWork>;

        std::vector<std::thread> m_threads;
        using WorkQueue = Base::BlockingQueue<BroadcastWorkPtr, BROADCAST_QUEUE_SIZE, false>;
        // One consumer per queue preserves each Zone's bootstrap/full/delta order.
        std::array<WorkQueue, BROADCAST_THREADPOOL_SIZE> m_workQueues;
        std::atomic<size_t> m_queuedWorkCount = 0; // Shared queue budget, not a per-worker multiplier.

        std::atomic<bool> m_running = false;
        void Initialize(INetworkSender* sender, const ISessionSnapshotReader& snapshots, CorePerfCollector* p, PacketWriter* pw) {
            networkSender = sender;
            sessionSnapshots = &snapshots;
            perfCollector = p;
            writer = pw;
        }
        bool IsReady() const {
            if (networkSender == nullptr) {
                sysLogger->LogError("BroadcastThreadPool", "iocp not initialized", {{"func", __func__}});
                return false;
            }
            if (sessionSnapshots == nullptr) {
                sysLogger->LogError("BroadcastThreadPool", "session snapshot reader not initialized", {{"func", __func__}});
                return false;
            }
            if (perfCollector == nullptr) {
                sysLogger->LogError("BroadcastThreadPool", "perfCollector not initialized", {{"func", __func__}});
                return false;
            }
            if (writer == nullptr) {
                sysLogger->LogError("BroadcastThreadPool", "writer not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }

        void ThreadFunc(size_t workerIndex);
        void SendBootstrap(const BroadcastWork& work) const;
        bool PrepareCellPacket(const BroadcastWork& work, int cellIndex, std::vector<std::shared_ptr<IPacket>>& chunks) const;
        void BroadcastCellSnapshot(const BroadcastWork& work, std::vector<std::vector<std::shared_ptr<IPacket>>>& cellChunks) const;
        void BroadcastSnapshot(const BroadcastWork& work, std::vector<std::vector<std::shared_ptr<IPacket>>>& cellChunks) const;
        bool Enqueue(BroadcastWorkPtr work);
        void Start();
        void Stop();

        INetworkSender* networkSender = nullptr;
        const ISessionSnapshotReader* sessionSnapshots = nullptr;
        CorePerfCollector* perfCollector = nullptr;
        PacketWriter* writer = nullptr;
        friend class Initializer;
        friend class ZoneBenchmarkAccess;
    public:
        ~BroadcastThreadPool() {
            Stop();
        }

        void EnqueueWork(std::vector<std::shared_ptr<IPacket>> headers, std::vector<std::shared_ptr<IPacket>> chunks, uint16_t zoneID);
        bool EnqueueCellWork(const std::vector<std::shared_ptr<IPacket>>& headers,
            const std::array<std::shared_ptr<IPacket>, CELLS_X * CELLS_Y>& cellChunks,
            const std::array<std::shared_ptr<IPacket>, CELLS_X * CELLS_Y>& entryChunks,
            const std::array<std::shared_ptr<IPacket>, CELLS_X * CELLS_Y>& exitChunks,
            const std::vector<uint16_t>& recipientCells, const std::vector<uint16_t>& previousCells,
            const std::vector<uint64_t>& recipientSessions, const std::vector<uint16_t>& recipientOffsets, uint16_t zoneID);
        bool EnqueueBootstrap(uint64_t sessionID, uint16_t zoneID,
            std::shared_ptr<IPacket> playerHeader, std::shared_ptr<IPacket> playerChunk,
            std::shared_ptr<IPacket> monsterHeader, std::shared_ptr<IPacket> monsterChunk);
    };

}

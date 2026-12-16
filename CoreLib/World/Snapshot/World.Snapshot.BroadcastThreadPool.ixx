module;
#include <cstddef>

export module Core.World.Snapshot.BroadcastThreadPool;
import <atomic>;
import <array>;
import <memory>;
import <thread>;
import <vector>;
import Base.Queue.Blocking;

import Core.LoggerGlobal;
import Core.World.Config;
import Core.Interface.INetworkSender;
import Core.Interface.IPacket;
import Core.World.Runtime.EventRouter.ISessionSnapshotReader;
import Core.PerfCollector;
import Core.Packet.Writer;

export namespace Core {
    class BroadcastThreadPool {
        struct BroadcastWork {
            std::vector<std::shared_ptr<IPacket>> headers;
            std::vector<std::shared_ptr<IPacket>> chunks;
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

        void ThreadFunc(size_t workerIndex);
        void SendBootstrap(const BroadcastWork& work) const;
        bool PrepareCellPacket(const BroadcastWork& work, int cellIndex, std::vector<std::shared_ptr<IPacket>>& chunks) const;
        void BroadcastSnapshot(const BroadcastWork& work, std::vector<std::vector<std::shared_ptr<IPacket>>>& cellChunks) const;
        bool Enqueue(BroadcastWorkPtr work);

        INetworkSender& networkSender;
        const ISessionSnapshotReader& sessionSnapshots;
        CorePerfCollector& perfCollector;
        PacketWriter& writer;
    public:
        BroadcastThreadPool(INetworkSender& sender, const ISessionSnapshotReader& snapshots,
            CorePerfCollector& perfCollector, PacketWriter& writer)
            : networkSender(sender), sessionSnapshots(snapshots), perfCollector(perfCollector), writer(writer) {}

        void Start();
        void Stop();

        ~BroadcastThreadPool() {
            Stop();
        }

        void EnqueueWork(std::vector<std::shared_ptr<IPacket>> headers, std::vector<std::shared_ptr<IPacket>> chunks, uint16_t zoneID);
        bool EnqueueBootstrap(uint64_t sessionID, uint16_t zoneID,
            std::shared_ptr<IPacket> playerHeader, std::shared_ptr<IPacket> playerChunk,
            std::shared_ptr<IPacket> monsterHeader, std::shared_ptr<IPacket> monsterChunk);
    };

}

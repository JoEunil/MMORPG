module;
#include <cstddef>
#include <atomic>
#include <array>
#include <memory>
#include <thread>
#include <vector>

export module Core.World.Snapshot.BroadcastThreadPool;
import Core.Initializer.Declaration;
export import Base.BlockingQueue;

export import Core.LoggerGlobal;
export import Core.World.WorldConfig;
export import Core.World.Cell;
import Core.Interface.INetworkSender;
import Core.Interface.IPacket;
import Core.World.Interface.ISessionSnapshotReader;
import Core.CorePerfCollector;
import Core.Packet.PacketWriter;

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
        void BroadcastSnapshot(const BroadcastWork& work, std::vector<std::vector<std::shared_ptr<IPacket>>>& cellChunks) const;
        bool Enqueue(BroadcastWorkPtr work);
        void Start();
        void Stop();

        INetworkSender* networkSender = nullptr;
        const ISessionSnapshotReader* sessionSnapshots = nullptr;
        CorePerfCollector* perfCollector = nullptr;
        PacketWriter* writer = nullptr;
        friend class Initializer;
    public:
        ~BroadcastThreadPool() {
            Stop();
        }

        void EnqueueWork(std::vector<std::shared_ptr<IPacket>> headers, std::vector<std::shared_ptr<IPacket>> chunks, uint16_t zoneID);
        bool EnqueueBootstrap(uint64_t sessionID, uint16_t zoneID,
            std::shared_ptr<IPacket> playerHeader, std::shared_ptr<IPacket> playerChunk,
            std::shared_ptr<IPacket> monsterHeader, std::shared_ptr<IPacket> monsterChunk);
    };

}

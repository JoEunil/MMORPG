module;
#include <cstdint>

module Core.World.Snapshot.BroadcastThreadPool;
import <algorithm>;
import <vector>;
import <memory>;
import <thread>;
import <atomic>;
import <sstream>;

import Core.LoggerGlobal;
import Core.PerfCollector;
import Core.Interface.IPacket;
import Core.World.Runtime.EventRouter.ISessionSnapshotReader;
import Core.Interface.INetworkSender;
import Core.Packet.Writer;
import Core.World.Cell;

namespace Core {
    void BroadcastThreadPool::ThreadFunc(size_t workerIndex) {
        auto tid = std::this_thread::get_id();
        std::stringstream ss;
        ss << tid;
        sysLogger->LogInfo("BroadcastThreadPool", "broadcast thread started", {{"func", __func__}, {"threadID", ss.str()}});

        auto& queue = m_workQueues[workerIndex];
        while (true) {
            BroadcastWorkPtr work;
            if (!queue.pop(work))
                break;
            m_queuedWorkCount.fetch_sub(1, std::memory_order_relaxed);
            perfCollector.AddBroadcastPopCnt();

            if (work->targetSessionID != 0)
                SendBootstrap(*work);
            else
                BroadcastSnapshot(*work);
        }
    }

    void BroadcastThreadPool::SendBootstrap(const BroadcastWork& work) const {
        if (work.headers.size() != 2 || work.chunks.size() != 2)
            return;
        for (size_t i = 0; i < work.headers.size(); ++i) {
            if (!work.headers[i] || !work.chunks[i])
                continue;
            auto chunks = std::make_shared<PacketChunks>();
            if (work.chunks[i]->GetLength() != 0)
                chunks->push_back(work.chunks[i]);
            networkSender.SendDataChunks(work.targetSessionID, work.headers[i], std::move(chunks));
        }
        perfCollector.AddBroadcastSendCnt(2);
    }

    std::shared_ptr<const PacketChunks> BroadcastThreadPool::PrepareCellPacket(const BroadcastWork& work, int cellIndex) const {
        auto chunks = std::make_shared<PacketChunks>();
        chunks->reserve(AOI[cellIndex].count);
        size_t length = 0;
        uint16_t count = 0;
        for (int neighbor : AOI[cellIndex]) {
            const auto& chunk = work.chunks[neighbor];
            if (!chunk)
                continue;
            length += chunk->GetLength();
            count += static_cast<uint16_t>(chunk->GetCount());
            chunks->push_back(chunk);
        }
        if (count == 0)
            return nullptr;
        writer.AddChunk(work.headers[cellIndex], length, count);
        return chunks;
    }

    void BroadcastThreadPool::BroadcastSnapshot(const BroadcastWork& work) const {
        const auto snapshot = sessionSnapshots.ReadSessionSnapshot(work.zoneID);
        if (!snapshot)
            return;
        const auto& recipientsByCell = *snapshot->data;
        size_t sentCount = 0;
        for (int cellIndex = 0; cellIndex < CELLS_X * CELLS_Y; ++cellIndex) {
            const auto& recipients = recipientsByCell[cellIndex];
            if (!work.headers[cellIndex] || recipients.empty())
                continue;
            const auto chunks = PrepareCellPacket(work, cellIndex);
            if (!chunks)
                continue;
            sentCount += recipients.size();
            for (auto session : recipients)
                networkSender.SendDataChunks(session, work.headers[cellIndex], chunks);
        }
        perfCollector.AddBroadcastSendCnt(sentCount);
    }

    void BroadcastThreadPool::Start() {
        m_threads.resize(BROADCAST_THREADPOOL_SIZE);
        m_running.store(true, std::memory_order_relaxed);
        for (int i = 0; i < BROADCAST_THREADPOOL_SIZE; i++)
        {
            m_threads[i] = std::thread(&BroadcastThreadPool::ThreadFunc, this, i);
        }
    }


    void BroadcastThreadPool::Stop() {
        if (!m_running.exchange(false, std::memory_order_relaxed))
            return;
        for (auto& queue : m_workQueues)
            queue.Stop();
        for (auto& t : m_threads)
        {
            if (t.joinable())
                t.join();
        }
    }

    bool BroadcastThreadPool::Enqueue(BroadcastWorkPtr work) {
        perfCollector.AddBroadcastEnqueueCnt();
        if (!m_running.load(std::memory_order_relaxed) || work->zoneID == 0 || work->zoneID > ZONE_COUNT) {
            perfCollector.AddBroadcastDropCnt();
            return false;
        }
        const auto queued = m_queuedWorkCount.fetch_add(1, std::memory_order_relaxed);
        if (queued < BROADCAST_QUEUE_SIZE) {
            auto& queue = m_workQueues[(work->zoneID - 1) % BROADCAST_THREADPOOL_SIZE];
            if (queue.push(std::move(work)))
                return true;
        }
        m_queuedWorkCount.fetch_sub(1, std::memory_order_relaxed);
        perfCollector.AddBroadcastDropCnt();
        return false;
    }

    void BroadcastThreadPool::EnqueueWork(std::vector<std::shared_ptr<IPacket>> headers, std::vector<std::shared_ptr<IPacket>> chunks, uint16_t zoneID) {
        if (headers.size() != CELLS_X * CELLS_Y || chunks.size() != headers.size()) {
            perfCollector.AddBroadcastDropCnt();
            return;
        }
        auto work = std::make_unique<BroadcastWork>();
        work->headers = std::move(headers);
        work->chunks = std::move(chunks);
        work->zoneID = zoneID;
        Enqueue(std::move(work));
    }

    bool BroadcastThreadPool::EnqueueBootstrap(uint64_t sessionID, uint16_t zoneID,
        std::shared_ptr<IPacket> playerHeader, std::shared_ptr<IPacket> playerChunk,
        std::shared_ptr<IPacket> monsterHeader, std::shared_ptr<IPacket> monsterChunk) {
        if (sessionID == 0
            || !playerHeader || !playerChunk || !monsterHeader || !monsterChunk) {
            perfCollector.AddBroadcastDropCnt();
            return false;
        }
        auto work = std::make_unique<BroadcastWork>();
        work->headers.reserve(2);
        work->headers.push_back(std::move(playerHeader));
        work->headers.push_back(std::move(monsterHeader));
        work->chunks.reserve(2);
        work->chunks.push_back(std::move(playerChunk));
        work->chunks.push_back(std::move(monsterChunk));
        work->zoneID = zoneID;
        work->targetSessionID = sessionID;
        return Enqueue(std::move(work));
    }
}

#include "pch.h"
#include <limits>
#include "BroadcastThreadPool.h"
#include "../../CorePerfCollector.h"
#include "../../Interface/IPacket.h"
#include "../Interface/ISessionSnapshotReader.h"
#include "../../Interface/INetworkSender.h"
#include "../../Packet/PacketWriter.h"
#include "../Cell.h"
#include <algorithm>
namespace Core {
    void BroadcastThreadPool::ThreadFunc(size_t workerIndex) {
        auto tid = std::this_thread::get_id();
        std::stringstream ss;
        ss << tid;
        sysLogger->LogInfo("BroadcastThreadPool", "broadcast thread started", {{"func", __func__}, {"threadID", ss.str()}});

        // Reuse each cell's chunk capacity across work items.
        std::vector<std::vector<std::shared_ptr<IPacket>>> cellChunks(CELLS_X * CELLS_Y);
        auto& queue = m_workQueues[workerIndex];
        while (true) {
            BroadcastWorkPtr work;
            if (!queue.pop(work))
                break;
            m_queuedWorkCount.fetch_sub(1, std::memory_order_relaxed);
            perfCollector->AddBroadcastPopCnt();

            if (work->targetSessionID != 0)
                SendBootstrap(*work);
            else
                BroadcastSnapshot(*work, cellChunks);
        }
    }

    void BroadcastThreadPool::SendBootstrap(const BroadcastWork& work) const {
        if (work.headers.size() != 2 || work.chunks.size() != 2)
            return;
        for (size_t i = 0; i < work.headers.size(); ++i) {
            if (!work.headers[i] || !work.chunks[i])
                continue;
            std::vector<std::shared_ptr<IPacket>> chunks;
            if (work.chunks[i]->GetLength() != 0)
                chunks.push_back(work.chunks[i]);
            networkSender->SendDataChunks(work.targetSessionID, work.headers[i], chunks);
        }
        perfCollector->AddBroadcastSendCnt(2);
    }

    bool BroadcastThreadPool::PrepareCellPacket(const BroadcastWork& work, int cellIndex, std::vector<std::shared_ptr<IPacket>>& chunks) const {
        size_t length = 0;
        uint16_t count = 0;
        chunks.clear();
        for (int neighbor : AOI[cellIndex]) {
            const auto& chunk = work.chunks[neighbor];
            if (!chunk)
                continue;
            length += chunk->GetLength();
            count += chunk->GetCount();
            chunks.push_back(chunk);
        }
        if (count == 0)
            return false;
        writer->AddChunk(work.headers[cellIndex], length, count);
        return true;
    }

    void BroadcastThreadPool::BroadcastSnapshot(const BroadcastWork& work, std::vector<std::vector<std::shared_ptr<IPacket>>>& cellChunks) const {
        if (work.directCells) {
            BroadcastCellSnapshot(work, cellChunks);
            return;
        }
        const auto snapshot = sessionSnapshots->ReadSessionSnapshot(work.zoneID);
        if (!snapshot)
            return;
        const auto& recipientsByCell = *snapshot->data;
        size_t sentCount = 0;
        for (int cellIndex = 0; cellIndex < CELLS_X * CELLS_Y; ++cellIndex) {
            if (!work.headers[cellIndex])
                continue;
            auto& chunks = cellChunks[cellIndex];
            if (!PrepareCellPacket(work, cellIndex, chunks))
                continue;
            sentCount += recipientsByCell[cellIndex].size();
            for (auto session : recipientsByCell[cellIndex])
                networkSender->SendDataChunks(session, work.headers[cellIndex], chunks);
        }
        perfCollector->AddBroadcastSendCnt(sentCount);

        // Release packet references before waiting for the next work item.
        for (auto& chunks : cellChunks)
            chunks.clear();
    }

    void BroadcastThreadPool::BroadcastCellSnapshot(const BroadcastWork& work,
        std::vector<std::vector<std::shared_ptr<IPacket>>>& cellChunks) const {
        size_t sentCount = 0;
        auto& chunks = cellChunks[0];
        for (size_t batch = 0; batch < work.cellBatchCount; ++batch) {
            const auto& header = work.cellHeaders[batch];
            if (!header) continue;
            chunks.clear();
            size_t length = 0;
            size_t count = 0;
            const auto append = [&](const std::shared_ptr<IPacket>& chunk) {
                if (!chunk || chunk->GetCount() == 0) return;
                length += chunk->GetLength(); count += chunk->GetCount();
                chunks.push_back(chunk);
            };
            const size_t current = work.recipientCells[batch], previous = work.previousCells[batch];
            const auto visibleFrom = [](size_t observer, int source) {
                if (observer >= CELLS_X * CELLS_Y) return false;
                const auto& neighbors = AOI[observer];
                return std::find(neighbors.begin(), neighbors.end(), source) != neighbors.end();
            };
            // Still one packet. Keep source-Cell Chunk identity even across observer movement.
            if (previous < CELLS_X * CELLS_Y) for (int source : AOI[previous])
                if (!visibleFrom(current, source)) append(work.exitChunks[source]);
            for (int source : AOI[current])
                append(visibleFrom(previous, source) ? work.cellChunks[source] : work.entryChunks[source]);
            if (count == 0 || count > (std::numeric_limits<uint16_t>::max)()) continue;
            writer->AddChunk(header, length, static_cast<uint16_t>(count));
            for (uint16_t i = work.recipientOffsets[batch]; i < work.recipientOffsets[batch + 1]; ++i) {
                networkSender->SendDataChunks(work.recipientSessions[i], header, chunks);
                ++sentCount;
            }
        }
        chunks.clear();
        perfCollector->AddBroadcastSendCnt(sentCount);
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
        perfCollector->AddBroadcastEnqueueCnt();
        if (!m_running.load(std::memory_order_relaxed) || work->zoneID == 0 || work->zoneID > ZONE_COUNT) {
            perfCollector->AddBroadcastDropCnt();
            return false;
        }
        const auto queued = m_queuedWorkCount.fetch_add(1, std::memory_order_relaxed);
        if (queued < BROADCAST_QUEUE_SIZE) {
            auto& queue = m_workQueues[(work->zoneID - 1) % BROADCAST_THREADPOOL_SIZE];
            if (queue.push(std::move(work)))
                return true;
        }
        m_queuedWorkCount.fetch_sub(1, std::memory_order_relaxed);
        perfCollector->AddBroadcastDropCnt();
        return false;
    }

    void BroadcastThreadPool::EnqueueWork(std::vector<std::shared_ptr<IPacket>> headers, std::vector<std::shared_ptr<IPacket>> chunks, uint16_t zoneID) {
        if (headers.size() != CELLS_X * CELLS_Y || chunks.size() != headers.size()) {
            perfCollector->AddBroadcastDropCnt();
            return;
        }
        auto work = std::make_unique<BroadcastWork>();
        work->headers = std::move(headers);
        work->chunks = std::move(chunks);
        work->zoneID = zoneID;
        Enqueue(std::move(work));
    }

    bool BroadcastThreadPool::EnqueueCellWork(const std::vector<std::shared_ptr<IPacket>>& headers,
        const std::array<std::shared_ptr<IPacket>, CELLS_X * CELLS_Y>& cellChunks,
        const std::array<std::shared_ptr<IPacket>, CELLS_X * CELLS_Y>& entryChunks,
        const std::array<std::shared_ptr<IPacket>, CELLS_X * CELLS_Y>& exitChunks,
        const std::vector<uint16_t>& recipientCells, const std::vector<uint16_t>& previousCells,
        const std::vector<uint64_t>& recipientSessions, const std::vector<uint16_t>& recipientOffsets, uint16_t zoneID) {
        constexpr size_t maxBatches = CELLS_X * CELLS_Y * (CELLS_X * CELLS_Y + 1);
        if (headers.empty()) return true;
        if (headers.size() > maxBatches || previousCells.size() != headers.size() || recipientCells.size() != headers.size() || recipientOffsets.size() != headers.size() + 1 ||
            recipientSessions.size() > MAX_ZONE_CAPACITY || recipientOffsets.front() != 0 ||
            recipientOffsets.back() != recipientSessions.size() || !std::is_sorted(recipientOffsets.begin(), recipientOffsets.end()) ||
            std::any_of(recipientCells.begin(), recipientCells.end(), [](auto cell) { return cell >= CELLS_X * CELLS_Y; }) ||
            std::any_of(previousCells.begin(), previousCells.end(), [](auto cell) { return cell > CELLS_X * CELLS_Y; }))
            return false;
        auto work = std::make_unique<BroadcastWork>();
        work->directCells = true;
        work->zoneID = zoneID;
        work->cellBatchCount = static_cast<uint16_t>(headers.size());
        work->cellChunks = cellChunks; work->entryChunks = entryChunks; work->exitChunks = exitChunks;
        for (size_t batch = 0; batch < headers.size(); ++batch) {
            work->cellHeaders[batch] = headers[batch];
            work->previousCells[batch] = previousCells[batch];
            work->recipientCells[batch] = recipientCells[batch];
        }
        std::copy(recipientSessions.begin(), recipientSessions.end(), work->recipientSessions.begin());
        std::copy(recipientOffsets.begin(), recipientOffsets.end(), work->recipientOffsets.begin());
        return Enqueue(std::move(work));
    }

    bool BroadcastThreadPool::EnqueueBootstrap(uint64_t sessionID, uint16_t zoneID,
        std::shared_ptr<IPacket> playerHeader, std::shared_ptr<IPacket> playerChunk,
        std::shared_ptr<IPacket> monsterHeader, std::shared_ptr<IPacket> monsterChunk) {
        if (sessionID == 0
            || !playerHeader || !playerChunk || !monsterHeader || !monsterChunk) {
            perfCollector->AddBroadcastDropCnt();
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

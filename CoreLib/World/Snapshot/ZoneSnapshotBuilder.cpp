module;
#include <utility>
#include <cstdint>
#include <memory>

module Core.World.Snapshot.ZoneSnapshotBuilder;

import Core.World.Snapshot.BroadcastThreadPool;
import Core.World.Cell;
import Core.Packet.PacketWriter;
import Core.LoggerGlobal;

namespace Core {
    ZoneSnapshotBuilder::ZoneSnapshotBuilder(PacketWriter& packetWriter, BroadcastThreadPool& broadcastPool,
        uint16_t zoneID, uint64_t generation, Kind kind)
        : writer(packetWriter), broadcast(broadcastPool), m_zoneID(zoneID),
          m_chunks(CELLS_X * CELLS_Y), m_headers(CELLS_X * CELLS_Y) {
        const bool useGiant = kind == Kind::CharacterFull;
        for (int y = 0; y < CELLS_Y; ++y) {
            for (int x = 0; x < CELLS_X; ++x) {
                const int index = y * CELLS_X + x;
                auto chunk = writer.GetInitialChunk(useGiant);
                auto header = CreateHeader(kind, generation);
                if (!chunk || !header) {
                    sysLogger->LogError("ZoneSnapshotBuilder", "failed to acquire packet", {{"func", __func__}, {"zoneID", m_zoneID}, {"cellX", x}, {"cellY", y}});
                    continue;
                }
                m_chunks[index] = std::move(chunk);
                m_headers[index] = std::move(header);
            }
        }
    }

    std::shared_ptr<IPacket> ZoneSnapshotBuilder::CreateHeader(Kind kind, uint64_t generation) {
        switch (kind) {
        case Kind::CharacterFull: return writer.GetFullHeader(m_zoneID, generation);
        case Kind::MonsterFull: return writer.GetMonsterFullHeader(m_zoneID, generation);
        case Kind::Action: return writer.GetActionHeader(m_zoneID, generation);
        }
        return nullptr;
    }

    bool ZoneSnapshotBuilder::HasCell(int cellIndex) const {
        return m_chunks[cellIndex] != nullptr && m_headers[cellIndex] != nullptr;
    }

    bool ZoneSnapshotBuilder::AppendCharacterFull(int cellIndex, const CharacterState& character) {
        return writer.WriteFullField(m_chunks[cellIndex], character);
    }

    bool ZoneSnapshotBuilder::AppendMonsterFull(int cellIndex, const MonsterState& monster) {
        return writer.WriteMonsterFullField(m_chunks[cellIndex], monster, m_zoneID);
    }

    bool ZoneSnapshotBuilder::AppendAction(int cellIndex, const ActionResult& action) {
        return writer.WriteActionField(m_chunks[cellIndex], action);
    }

    void ZoneSnapshotBuilder::DiscardCell(int cellIndex) {
        m_chunks[cellIndex].reset();
    }

    void ZoneSnapshotBuilder::Publish() {
        broadcast.EnqueueWork(m_headers, m_chunks, m_zoneID);
    }
}

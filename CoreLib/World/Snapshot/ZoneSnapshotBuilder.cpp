#include "pch.h"
#include "ZoneSnapshotBuilder.h"
#include <utility>

#include "BroadcastThreadPool.h"
#include "../Cell.h"
#include "../../Packet/PacketWriter.h"
#include "../../LoggerGlobal.h"

namespace Core {
    ZoneSnapshotBuilder::ZoneSnapshotBuilder(PacketWriter& packetWriter, BroadcastThreadPool& broadcastPool,
        uint16_t zoneID, uint64_t generation, Kind kind)
        : writer(packetWriter), broadcast(broadcastPool), m_zoneID(zoneID),
          m_chunks(CELLS_X * CELLS_Y), m_headers(CELLS_X * CELLS_Y) {
        const bool useGiant = kind == Kind::CharacterDelta || kind == Kind::CharacterFull;
        for (int y = 0; y < CELLS_Y; ++y) {
            for (int x = 0; x < CELLS_X; ++x) {
                const int index = y * CELLS_X + x;
                auto chunk = writer.GetInitialChunk(useGiant);
                auto header = CreateHeader(kind, generation);
                if (!chunk || !header) {
                    m_acquiredAllCells = false;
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
        case Kind::CharacterDelta: return writer.GetDeltaHeader(m_zoneID, generation);
        case Kind::CharacterFull: return writer.GetFullHeader(m_zoneID, generation);
        case Kind::MonsterDelta: return writer.GetMonsterDeltaHeader(m_zoneID, generation);
        case Kind::MonsterFull: return writer.GetMonsterFullHeader(m_zoneID, generation);
        case Kind::Action: return writer.GetActionHeader(m_zoneID, generation);
        }
        return nullptr;
    }

    bool ZoneSnapshotBuilder::HasCell(int cellIndex) const {
        return m_chunks[cellIndex] != nullptr && m_headers[cellIndex] != nullptr;
    }

    int ZoneSnapshotBuilder::AppendCharacterDelta(int cellIndex, const CharacterState& character) {
        return writer.WriteCharacterDeltaFields(m_chunks[cellIndex], character);
    }

    bool ZoneSnapshotBuilder::AppendCharacterFull(int cellIndex, const CharacterState& character) {
        return writer.WriteFullField(m_chunks[cellIndex], character);
    }

    int ZoneSnapshotBuilder::AppendMonsterDelta(int cellIndex, const MonsterState& monster) {
        return writer.WriteMonsterDeltaFields(m_chunks[cellIndex], monster);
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

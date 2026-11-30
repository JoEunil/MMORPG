#include "pch.h"
#include "ZoneState.h"
#include "ZoneSnapshotBuilder.h"
#include "BroadcastThreadPool.h"
#include "../Interface/IPacket.h"
#include "../Interface/ILogger.h"
#include "../Packet/PacketWriter.h"

namespace Core {
    namespace {
        template<typename Tracker>
        size_t CountDeltaFields(const Tracker& tracker) {
            size_t count = 0;
            for (size_t cell = 0; cell < tracker.CellChunks().size(); ++cell) {
                if (const auto& chunk = tracker.CellChunks()[cell]) count += chunk->GetCount();
                if (const auto& chunk = tracker.EntryChunks()[cell]) count += chunk->GetCount();
                if (const auto& chunk = tracker.ExitChunks()[cell]) count += chunk->GetCount();
            }
            return count;
        }
    }

    bool ZoneState::ZoneSnapshotPublisher::EnqueueBootstrap(uint64_t sessionID, uint64_t ownershipEpoch, uint64_t bootstrapID) {
        if (zone.broadcast == nullptr || zone.writer == nullptr)
            return false;
        auto* own = zone.FindCharacter(sessionID);
        if (!own || ownershipEpoch == 0 || bootstrapID == 0)
            return false;
        const auto& character = *own;
        const int ownCell = character.cellY * CELLS_X + character.cellX;
        auto players = zone.writer->GetBootstrapFullHeader(false, zone.m_zoneID, zone.m_lifecycle.GetGeneration(), ownershipEpoch, bootstrapID);
        auto playerChunk = zone.writer->GetInitialChunk(true);
        auto monsters = zone.writer->GetBootstrapFullHeader(true, zone.m_zoneID, zone.m_lifecycle.GetGeneration(), ownershipEpoch, bootstrapID);
        auto monsterChunk = zone.writer->GetInitialChunk(true);
        if (!players || !playerChunk || !monsters || !monsterChunk)
            return false;
        size_t playerBytes = 0;
        uint16_t playerCount = 0;
        for (int cellIndex : AOI[ownCell]) {
            const int cy = cellIndex / CELLS_X;
            const int cx = cellIndex % CELLS_X;
            for (uint64_t member : zone.m_cells[cy][cx].charSessions) {
                const auto* memberCharacter = zone.FindCharacter(member);
                if (!memberCharacter || !zone.writer->WriteFullField(playerChunk, *memberCharacter))
                    return false;
                playerBytes += sizeof(FullStateField);
                ++playerCount;
            }
        }
        size_t monsterBytes = 0;
        uint16_t monsterCount = 0;
        for (int cellIndex : AOI[ownCell]) {
            const int cy = cellIndex / CELLS_X;
            const int cx = cellIndex % CELLS_X;
            for (uint16_t index : zone.m_cells[cy][cx].monsterIndexes) {
                if (index >= zone.m_monsters.Size() || !zone.writer->WriteMonsterFullField(monsterChunk, zone.m_monsters.At(index), zone.m_zoneID))
                    return false;
                monsterBytes += sizeof(MonsterFullField);
                ++monsterCount;
            }
        }
        zone.writer->AddChunk(players, playerBytes, playerCount);
        zone.writer->AddChunk(monsters, monsterBytes, monsterCount);
        // The Zone worker captures and enqueues bootstrap before producing later deltas.
        return zone.broadcast->EnqueueBootstrap(sessionID, zone.m_zoneID, std::move(players), std::move(playerChunk), std::move(monsters), std::move(monsterChunk));
    }

    void ZoneState::ZoneSnapshotPublisher::UpdateSessionSnapshot() {
        for (int i = 0; i < CELLS_Y; i++) {
            for (int j = 0; j < CELLS_X; j++) {
                int idx = i * CELLS_X + j;
                (*zone.sessionSnapshotWriter)[idx].clear();
                for (auto& session : zone.m_cells[i][j].charSessions)
                    (*zone.sessionSnapshotWriter)[idx].push_back(session);
            }
        }
        zone.tripleBuffer.Write(zone.sessionSnapshotWriter);
    }

    void ZoneState::ZoneSnapshotPublisher::DeltaSnapshot() {
        UpdateSessionSnapshot();
        zone.m_userCnt.store(zone.m_characters.Size(), std::memory_order_relaxed);
        zone.m_characterDeltas.Build(*zone.writer, zone.m_zoneID, zone.m_lifecycle.GetGeneration());
        // Count each built shared Chunk once, independently of recipients and enqueue success.
        zone.perfCollector->AddDeltaFieldCnt(zone.m_zoneID, CountDeltaFields(zone.m_characterDeltas));
        zone.broadcast->EnqueueCellWork(zone.m_characterDeltas.Headers(), zone.m_characterDeltas.CellChunks(),
            zone.m_characterDeltas.EntryChunks(), zone.m_characterDeltas.ExitChunks(),
            zone.m_characterDeltas.RecipientCells(), zone.m_characterDeltas.PreviousCells(),
            zone.m_characterDeltas.RecipientSessions(), zone.m_characterDeltas.RecipientOffsets(), zone.m_zoneID);
        zone.m_characterDeltas.ReleasePackets();
        for (auto& character : zone.m_characters.All()) character.dirtyBit = 0;
        for (auto& row : zone.m_cells)
            for (auto& cell : row) cell.dirtyChar.clear();
    }

    void ZoneState::ZoneSnapshotPublisher::FullSnapshot() {
        UpdateSessionSnapshot();
        zone.perfCollector->UpdateClientCnt(zone.m_zoneID, zone.m_characters.Size());
        if (zone.m_characters.Empty())
            return;
        ZoneSnapshotBuilder snapshot(*zone.writer, *zone.broadcast, zone.m_zoneID, zone.m_lifecycle.GetGeneration(), ZoneSnapshotBuilder::Kind::CharacterFull);

        for (int i = 0; i < CELLS_Y; i++) {
            for (int j = 0; j < CELLS_X; j++) {
                auto& cell = zone.m_cells[i][j];
                cell.dirtyChar.clear();
                int idx = i * CELLS_X + j;
                if (!snapshot.HasCell(idx))
                    continue;
                for (auto& session : cell.charSessions) {
                    auto& character = zone.m_characters.AtSession(session);
                    snapshot.AppendCharacterFull(idx, character);
                }
            }
        }
        snapshot.Publish();
    }

    void ZoneState::ZoneSnapshotPublisher::DeltaSnapshotMonster() {
        ++zone.m_deltaTickCounter;
        if (zone.m_deltaTickCounter & 1) return;
        zone.m_monsterDeltas.Build(*zone.writer, zone.m_zoneID, zone.m_lifecycle.GetGeneration());
        zone.perfCollector->AddMonsterDeltaFieldCnt(zone.m_zoneID, CountDeltaFields(zone.m_monsterDeltas));
        zone.broadcast->EnqueueCellWork(zone.m_monsterDeltas.Headers(), zone.m_monsterDeltas.CellChunks(),
            zone.m_monsterDeltas.EntryChunks(), zone.m_monsterDeltas.ExitChunks(),
            zone.m_monsterDeltas.RecipientCells(), zone.m_monsterDeltas.PreviousCells(),
            zone.m_monsterDeltas.RecipientSessions(), zone.m_monsterDeltas.RecipientOffsets(), zone.m_zoneID);
        zone.m_monsterDeltas.ReleasePackets();
        for (auto& monster : zone.m_monsters.All()) {
            monster.dirtyBit = 0;
            monster.attacked = 0;
        }
    }

    void ZoneState::ZoneSnapshotPublisher::FullSnapshotMonster() {
        zone.perfCollector->UpdateMonsterCnt(zone.m_zoneID, zone.m_monsters.Size());
        ZoneSnapshotBuilder snapshot(*zone.writer, *zone.broadcast, zone.m_zoneID, zone.m_lifecycle.GetGeneration(), ZoneSnapshotBuilder::Kind::MonsterFull);

        for (int i = 0; i < CELLS_Y; i++) {
            for (int j = 0; j < CELLS_X; j++) {
                auto& cell = zone.m_cells[i][j];
                int idx = i * CELLS_X + j;

                if (!snapshot.HasCell(idx))
                    continue;
                for (auto& monsterIdx : cell.monsterIndexes) {
                    auto& monster = zone.m_monsters.At(monsterIdx);
                    if (monster.hp == 0 && !(monster.dirtyBit & 0x01))
                        continue;
                    if (!snapshot.AppendMonsterFull(idx, monster)) {
                        continue;
                    }
                    monster.attacked = 0;
                    monster.dirtyBit = 0x0;
                }
            }
        }
        snapshot.Publish();
    }

    void ZoneState::ZoneSnapshotPublisher::ActionSnapshot() {
        ZoneSnapshotBuilder snapshot(*zone.writer, *zone.broadcast, zone.m_zoneID, zone.m_lifecycle.GetGeneration(), ZoneSnapshotBuilder::Kind::Action);

        for (int i = 0; i < CELLS_Y; i++) {
            for (int j = 0; j < CELLS_X; j++) {
                bool wroteField = false;
                auto& cell = zone.m_cells[i][j];
                int idx = i * CELLS_X + j;
                if (!snapshot.HasCell(idx))
                    continue;
                zone.perfCollector->AddActionFieldCnt(zone.m_zoneID, cell.actionResults.size());
                for (auto& actionRes : cell.actionResults) {
                    snapshot.AppendAction(idx, actionRes);
                    wroteField = true;
                }
                cell.actionResults.clear();
                if (!wroteField)
                    snapshot.DiscardCell(idx);
            }
        }
        snapshot.Publish();
    }
}

#include "pch.h"
#include "ZoneSnapshotPublisher.h"
#include "ZoneSnapshotBuilder.h"
#include "BroadcastThreadPool.h"
#include "../Interface/IPacket.h"
#include "../Interface/ILogger.h"
#include "../Packet/PacketWriter.h"

namespace Core {

    bool ZoneState::ZoneSnapshotPublisher::EnqueueBootstrap(uint64_t sessionID, uint64_t ownershipEpoch, uint64_t bootstrapID) {
        if (zone.broadcast == nullptr || zone.writer == nullptr)
            return false;
        auto* own = zone.FindCharacter(sessionID);
        if (!own || ownershipEpoch == 0 || bootstrapID == 0)
            return false;
        const auto& character = *own;
        const int ownCell = character.cellY * CELLS_X + character.cellX;
        auto players = zone.writer->GetBootstrapFullHeader(false, zone.m_zoneID, zone.m_generation, ownershipEpoch, bootstrapID);
        auto playerChunk = zone.writer->GetInitialChunk(true);
        auto monsters = zone.writer->GetBootstrapFullHeader(true, zone.m_zoneID, zone.m_generation, ownershipEpoch, bootstrapID);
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
        ZoneSnapshotBuilder snapshot(*zone.writer, *zone.broadcast, zone.m_zoneID, zone.m_generation, ZoneSnapshotBuilder::Kind::CharacterDelta);

        for (int i = 0; i < CELLS_Y; i++) {
            for (int j = 0; j < CELLS_X; j++) {
                auto& cell = zone.m_cells[i][j];
                int idx = i * CELLS_X + j;
                int loop = DELTA_UPDATE_COUNT;
                int iterCnt = 0;
                if (!snapshot.HasCell(idx))
                    continue;
                while (!cell.dirtyChar.empty() && loop--) {
                    auto& internalID = cell.dirtyChar.back();
                    auto* found = zone.m_characters.FindByInternalID(internalID);
                    if (found) {
                        auto& character = *found;
                        if (character.dirtyBit == 0x00) {
                            cell.dirtyChar.pop_back();
                            continue;
                        }
                        iterCnt += snapshot.AppendCharacterDelta(idx, character);
                        character.dirtyBit = 0x00;
                    }
                    cell.dirtyChar.pop_back();
                }
                zone.perfCollector->AddDeltaFieldCnt(zone.m_zoneID, iterCnt);
                if (iterCnt == 0) {
                    snapshot.DiscardCell(idx);
                }
            }
        }

        snapshot.Publish();
    }

    void ZoneState::ZoneSnapshotPublisher::FullSnapshot() {
        UpdateSessionSnapshot();
        zone.perfCollector->UpdateClientCnt(zone.m_zoneID, zone.m_characters.Size());
        if (zone.m_characters.Empty())
            return;
        ZoneSnapshotBuilder snapshot(*zone.writer, *zone.broadcast, zone.m_zoneID, zone.m_generation, ZoneSnapshotBuilder::Kind::CharacterFull);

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
        if (zone.m_monsterCellsChanged) {
            FullSnapshotMonster();
            return;
        }
        zone.m_deltaTickCounter++;
        if (zone.m_deltaTickCounter & 1) {
            // 2틱 당 한번만 처리
            return;
        }
        ZoneSnapshotBuilder snapshot(*zone.writer, *zone.broadcast, zone.m_zoneID, zone.m_generation, ZoneSnapshotBuilder::Kind::MonsterDelta);

        for (int i = 0; i < CELLS_Y; i++) {
            for (int j = 0; j < CELLS_X; j++) {
                auto& cell = zone.m_cells[i][j];
                int idx = i * CELLS_X + j;
                int loop = DELTA_UPDATE_COUNT * 2;
                int iterCnt = 0;
                if (!snapshot.HasCell(idx))
                    continue;
                for (int k = 0; k < cell.monsterIndexes.size() && loop--; k++) {
                    auto& monster = zone.m_monsters.At(cell.monsterIndexes[k]);
                    if (monster.dirtyBit == 0x00)
                        continue;
                    iterCnt += snapshot.AppendMonsterDelta(idx, monster);
                    monster.dirtyBit = 0x00;
                    monster.attacked = 0;
                }
                zone.perfCollector->AddMonsterDeltaFieldCnt(zone.m_zoneID, iterCnt);
            }
        }
        snapshot.Publish();
    }

    void ZoneState::ZoneSnapshotPublisher::FullSnapshotMonster() {
        zone.perfCollector->UpdateMonsterCnt(zone.m_zoneID, zone.m_monsters.Size());
        ZoneSnapshotBuilder snapshot(*zone.writer, *zone.broadcast, zone.m_zoneID, zone.m_generation, ZoneSnapshotBuilder::Kind::MonsterFull);
        bool complete = snapshot.AcquiredAllCells();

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
                        complete = false;
                        continue;
                    }
                    monster.attacked = 0;
                    monster.dirtyBit = 0x0;
                }
            }
        }
        snapshot.Publish();
        zone.m_monsterCellsChanged = !complete;
    }

    void ZoneState::ZoneSnapshotPublisher::ActionSnapshot() {
        ZoneSnapshotBuilder snapshot(*zone.writer, *zone.broadcast, zone.m_zoneID, zone.m_generation, ZoneSnapshotBuilder::Kind::Action);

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

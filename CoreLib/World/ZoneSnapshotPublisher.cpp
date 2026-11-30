#include "pch.h"
#include "ZoneSnapshotPublisher.h"
#include "ZoneMonsterStorage.h"
#include "CharacterDeltaTracker.h"
#include "MonsterDeltaTracker.h"
#include "WorldConfig.h"
#include "../CorePerfCollector.h"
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

    ZoneSnapshotPublisher::ZoneSnapshotPublisher(ZoneCells& zoneCells, ZoneCharacterStorage& characterStorage, ZoneMonsterStorage& monsters,
        CharacterDeltaTracker& characterTracker, MonsterDeltaTracker& monsterTracker, const uint64_t& currentGeneration, uint16_t id)
        : cells(zoneCells), characters(characterStorage), monsterStorage(monsters), characterDeltas(characterTracker), monsterDeltas(monsterTracker),
          generation(currentGeneration), zoneID(id) {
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

    bool ZoneSnapshotPublisher::EnqueueBootstrap(uint64_t sessionID, uint64_t ownershipEpoch, uint64_t bootstrapID) {
        if (broadcast == nullptr || writer == nullptr)
            return false;
        auto* own = characters.Find(sessionID);
        if (!own || ownershipEpoch == 0 || bootstrapID == 0)
            return false;
        const auto& character = *own;
        const int ownCell = character.cellY * CELLS_X + character.cellX;
        auto players = writer->GetBootstrapFullHeader(false, zoneID, generation, ownershipEpoch, bootstrapID);
        auto playerChunk = writer->GetInitialChunk(true);
        auto monsters = writer->GetBootstrapFullHeader(true, zoneID, generation, ownershipEpoch, bootstrapID);
        auto monsterChunk = writer->GetInitialChunk(true);
        if (!players || !playerChunk || !monsters || !monsterChunk)
            return false;
        size_t playerBytes = 0;
        uint16_t playerCount = 0;
        for (int cellIndex : AOI[ownCell]) {
            const int cy = cellIndex / CELLS_X;
            const int cx = cellIndex % CELLS_X;
            for (uint64_t member : cells[cy][cx].charSessions) {
                const auto* memberCharacter = characters.Find(member);
                if (!memberCharacter || !writer->WriteFullField(playerChunk, *memberCharacter))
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
            for (uint16_t index : cells[cy][cx].monsterIndexes) {
                if (index >= monsterStorage.Size() || !writer->WriteMonsterFullField(monsterChunk, monsterStorage.At(index), zoneID))
                    return false;
                monsterBytes += sizeof(MonsterFullField);
                ++monsterCount;
            }
        }
        writer->AddChunk(players, playerBytes, playerCount);
        writer->AddChunk(monsters, monsterBytes, monsterCount);
        // The Zone worker captures and enqueues bootstrap before producing later deltas.
        return broadcast->EnqueueBootstrap(sessionID, zoneID, std::move(players), std::move(playerChunk), std::move(monsters), std::move(monsterChunk));
    }

    void ZoneSnapshotPublisher::UpdateSessionSnapshot() {
        for (int i = 0; i < CELLS_Y; i++) {
            for (int j = 0; j < CELLS_X; j++) {
                int idx = i * CELLS_X + j;
                (*sessionSnapshotWriter)[idx].clear();
                for (auto& session : cells[i][j].charSessions)
                    (*sessionSnapshotWriter)[idx].push_back(session);
            }
        }
        tripleBuffer.Write(sessionSnapshotWriter);
    }

    void ZoneSnapshotPublisher::DeltaSnapshot() {
        UpdateSessionSnapshot();
        userCnt.store(characters.Size(), std::memory_order_relaxed);
        characterDeltas.Build(*writer, zoneID, generation);
        // Count each built shared Chunk once, independently of recipients and enqueue success.
        perfCollector->AddDeltaFieldCnt(zoneID, CountDeltaFields(characterDeltas));
        broadcast->EnqueueCellWork(characterDeltas.Headers(), characterDeltas.CellChunks(),
            characterDeltas.EntryChunks(), characterDeltas.ExitChunks(),
            characterDeltas.RecipientCells(), characterDeltas.PreviousCells(),
            characterDeltas.RecipientSessions(), characterDeltas.RecipientOffsets(), zoneID);
        characterDeltas.ReleasePackets();
        for (auto& character : characters.All()) character.dirtyBit = 0;
        for (auto& row : cells)
            for (auto& cell : row) cell.dirtyChar.clear();
    }

    void ZoneSnapshotPublisher::FullSnapshot() {
        UpdateSessionSnapshot();
        perfCollector->UpdateClientCnt(zoneID, characters.Size());
        if (characters.Empty())
            return;
        ZoneSnapshotBuilder snapshot(*writer, *broadcast, zoneID, generation, ZoneSnapshotBuilder::Kind::CharacterFull);

        for (int i = 0; i < CELLS_Y; i++) {
            for (int j = 0; j < CELLS_X; j++) {
                auto& cell = cells[i][j];
                cell.dirtyChar.clear();
                int idx = i * CELLS_X + j;
                if (!snapshot.HasCell(idx))
                    continue;
                for (auto& session : cell.charSessions) {
                    auto& character = characters.AtSession(session);
                    snapshot.AppendCharacterFull(idx, character);
                }
            }
        }
        snapshot.Publish();
    }

    void ZoneSnapshotPublisher::DeltaSnapshotMonster() {
        ++deltaTickCounter;
        if (deltaTickCounter & 1) return;
        monsterDeltas.Build(*writer, zoneID, generation);
        perfCollector->AddMonsterDeltaFieldCnt(zoneID, CountDeltaFields(monsterDeltas));
        broadcast->EnqueueCellWork(monsterDeltas.Headers(), monsterDeltas.CellChunks(),
            monsterDeltas.EntryChunks(), monsterDeltas.ExitChunks(),
            monsterDeltas.RecipientCells(), monsterDeltas.PreviousCells(),
            monsterDeltas.RecipientSessions(), monsterDeltas.RecipientOffsets(), zoneID);
        monsterDeltas.ReleasePackets();
        for (auto& monster : monsterStorage.All()) {
            monster.dirtyBit = 0;
            monster.attacked = 0;
        }
    }

    void ZoneSnapshotPublisher::FullSnapshotMonster() {
        perfCollector->UpdateMonsterCnt(zoneID, monsterStorage.Size());
        ZoneSnapshotBuilder snapshot(*writer, *broadcast, zoneID, generation, ZoneSnapshotBuilder::Kind::MonsterFull);

        for (int i = 0; i < CELLS_Y; i++) {
            for (int j = 0; j < CELLS_X; j++) {
                auto& cell = cells[i][j];
                int idx = i * CELLS_X + j;

                if (!snapshot.HasCell(idx))
                    continue;
                for (auto& monsterIdx : cell.monsterIndexes) {
                    auto& monster = monsterStorage.At(monsterIdx);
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

    void ZoneSnapshotPublisher::ActionSnapshot() {
        ZoneSnapshotBuilder snapshot(*writer, *broadcast, zoneID, generation, ZoneSnapshotBuilder::Kind::Action);

        for (int i = 0; i < CELLS_Y; i++) {
            for (int j = 0; j < CELLS_X; j++) {
                bool wroteField = false;
                auto& cell = cells[i][j];
                int idx = i * CELLS_X + j;
                if (!snapshot.HasCell(idx))
                    continue;
                perfCollector->AddActionFieldCnt(zoneID, cell.actionResults.size());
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

#include "pch.h"
#include "MonsterDeltaTracker.h"
#include "../../Packet/PacketWriter.h"
#include "../../Interface/IPacket.h"
#include <algorithm>

namespace Core {
    MonsterDeltaTracker::MonsterDeltaTracker(ZoneCells& zoneCells, ZoneMonsterStorage& storage)
        : cells(zoneCells), actors(storage) {
        headers.reserve(MaxBatches); recipientCells.reserve(MaxBatches); previousCells.reserve(MaxBatches);
        recipientSessions.reserve(MAX_ZONE_CAPACITY); recipientOffsets.reserve(MaxBatches + 1);
        previousRecipientCells.reserve(MAX_ZONE_CAPACITY);
        for (size_t cell = 0; cell < CellCount; ++cell) {
            previousMembers[cell].reserve(MAX_MONSTER_COUNT); currentMembers[cell].reserve(MAX_MONSTER_COUNT);
            recipients[cell].reserve(MAX_ZONE_CAPACITY);
        }
    }

    void MonsterDeltaTracker::ReleasePackets() {
        headers.clear();
        for (size_t cell = 0; cell < CellCount; ++cell) {
            cellChunks[cell].reset(); entryChunks[cell].reset(); exitChunks[cell].reset();
        }
    }

    void MonsterDeltaTracker::Build(PacketWriter& writer, uint16_t zoneID, uint64_t generation) {
        ReleasePackets(); recipientCells.clear(); previousCells.clear();
        recipientSessions.clear(); recipientOffsets.clear(); recipientOffsets.push_back(0);
        std::array<bool, CellCount> needsEntry{}, needsExit{};
        const auto visibleFrom = [](size_t observer, size_t source) {
            if (observer >= CellCount) return false;
            const auto& neighbors = AOI[observer];
            return std::find(neighbors.begin(), neighbors.end(), source) != neighbors.end();
        };
        // Only remember Cell membership. No recipient-specific entity/AOI set comparison.
        for (size_t cell = 0; cell < CellCount; ++cell) {
            const auto& source = cells[cell / CELLS_X][cell % CELLS_X];
            recipients[cell].assign(source.charSessions.begin(), source.charSessions.end());
            std::sort(recipients[cell].begin(), recipients[cell].end());
            auto& members = currentMembers[cell]; members.clear();
            for (auto id : source.monsterIndexes)
                if (id < actors.Size() && actors.At(id).hp > 0) members.push_back(id);
            std::sort(members.begin(), members.end());
            for (size_t i = 0; i < recipients[cell].size(); ++i) {
                const auto previous = std::lower_bound(previousRecipientCells.begin(), previousRecipientCells.end(),
                    std::pair<uint64_t, uint16_t>{recipients[cell][i], 0});
                oldRecipientCells[i] = previous != previousRecipientCells.end() && previous->first == recipients[cell][i]
                    ? previous->second : static_cast<uint16_t>(CellCount);
            }
            for (size_t old = 0; old <= CellCount; ++old) {
                if (std::find(oldRecipientCells.begin(), oldRecipientCells.begin() + recipients[cell].size(), old) ==
                    oldRecipientCells.begin() + recipients[cell].size()) continue;
                recipientCells.push_back(static_cast<uint16_t>(cell)); previousCells.push_back(static_cast<uint16_t>(old));
                for (size_t i = 0; i < recipients[cell].size(); ++i)
                    if (oldRecipientCells[i] == old) recipientSessions.push_back(recipients[cell][i]);
                recipientOffsets.push_back(static_cast<uint16_t>(recipientSessions.size()));
                for (int sourceCell : AOI[cell])
                    if (!visibleFrom(old, sourceCell)) needsEntry[sourceCell] = true;
                if (old < CellCount) for (int sourceCell : AOI[old])
                    if (!visibleFrom(cell, sourceCell)) needsExit[sourceCell] = true;
            }
        }
        for (size_t cell = 0; cell < CellCount; ++cell) {
            const auto& before = previousMembers[cell];
            const auto& after = currentMembers[cell];
            bool complete = true;
            const auto acquire = [&](std::shared_ptr<IPacket>& packet) {
                if (!packet) packet = writer.GetInitialChunk(true);
                return packet != nullptr;
            };
            const auto add = [&](std::shared_ptr<IPacket>& packet, uint16_t id) {
                if (!acquire(packet)) return false;
                const auto* actor = id < actors.Size() ? &actors.At(id) : nullptr;
                return actor && writer.WriteMonsterAdd(packet, *actor, zoneID);
            };
            const auto remove = [&](std::shared_ptr<IPacket>& packet, uint16_t id) {
                return acquire(packet) && writer.WriteMonsterDeltaField(packet, id, static_cast<uint16_t>(DeltaControlField::Remove), uint32_t{0});
            };
            // Moving an entity emits Remove in its old Cell and Add in its new Cell.
            for (auto id : before) {
                if (!complete) break;
                if (std::binary_search(after.begin(), after.end(), id)) continue;
                if (id < actors.Size() && actors.At(id).hp == 0)
                    complete = acquire(cellChunks[cell]) && writer.WriteMonsterDeltaField(cellChunks[cell], id, 0, int32_t{0});
                else
                    complete = remove(cellChunks[cell], id);
            }
            for (auto id : after) {
                if (!complete) break;
                if (!std::binary_search(before.begin(), before.end(), id) || respawned[id]) {
                    complete = add(cellChunks[cell], id);
                } else {
                    const auto* actor = id < actors.Size() ? &actors.At(id) : nullptr;
                    if (actor && ((actor->dirtyBit & MonsterDirty::All) != 0 || actor->attacked != 0))
                        complete = acquire(cellChunks[cell]) && writer.WriteMonsterDeltaFields(cellChunks[cell], *actor) != 0;
                }
            }
            if (!complete) cellChunks[cell].reset();
            // Observer movement reuses source-Cell initial/removal chunks, not an AOI correction payload.
            if (needsEntry[cell]) {
                complete = true;
                for (auto id : after) if (!(complete = add(entryChunks[cell], id))) break;
                if (!complete) entryChunks[cell].reset();
            }
            if (needsExit[cell]) {
                complete = true;
                for (auto id : before) if (!(complete = remove(exitChunks[cell], id))) break;
                if (!complete) exitChunks[cell].reset();
            }
        }
        for (size_t batch = 0; batch < recipientCells.size(); ++batch)
            headers.push_back(writer.GetMonsterDeltaHeader(zoneID, generation));
        previousRecipientCells.clear();
        for (size_t cell = 0; cell < CellCount; ++cell) {
            previousMembers[cell].swap(currentMembers[cell]);
            for (auto session : recipients[cell]) previousRecipientCells.emplace_back(session, static_cast<uint16_t>(cell));
        }
        std::sort(previousRecipientCells.begin(), previousRecipientCells.end());
        respawned.fill(false);
    }
}

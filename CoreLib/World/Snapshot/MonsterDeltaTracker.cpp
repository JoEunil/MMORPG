module;
#include <algorithm>
#include <cstdint>
#include <memory>

module Core.World.Snapshot.MonsterDeltaTracker;

import Core.Packet.PacketWriter;
import Core.Interface.IPacket;
import Core.Packet.PacketConfig;
import Core.Packet.PacketTypes;
import Core.World.Cell;
import Core.World.Monster.MonsterState;
import Core.World.Storage.ZoneCharacterStorage;

namespace Core {
    MonsterDeltaTracker::MonsterDeltaTracker(ZoneCells& zoneCells, ZoneMonsterStorage& storage)
        : cells(zoneCells), actors(storage), headers(CellCount), cellChunks(CellCount) {
        for (size_t cell = 0; cell < CellCount; ++cell) {
            previousMembers[cell].reserve(MAX_MONSTER_COUNT);
            currentMembers[cell].reserve(MAX_MONSTER_COUNT);
        }
    }

    void MonsterDeltaTracker::ReleasePackets() {
        for (size_t cell = 0; cell < CellCount; ++cell) {
            headers[cell].reset();
            cellChunks[cell].reset();
        }
    }

    void MonsterDeltaTracker::Build(PacketWriter& writer, uint16_t zoneID, uint64_t generation) {
        ReleasePackets();
        for (size_t cell = 0; cell < CellCount; ++cell) {
            CollectMembers(cell);
            if (!BuildCell(writer, cell, zoneID))
                cellChunks[cell].reset();
            if (!cells[cell / CELLS_X][cell % CELLS_X].charSessions.empty())
                headers[cell] = writer.GetMonsterDeltaHeader(zoneID, generation);
            previousMembers[cell].swap(currentMembers[cell]);
        }
        respawned.fill(false);
    }

    void MonsterDeltaTracker::CollectMembers(size_t cell) {
        auto& members = currentMembers[cell];
        members.clear();
        for (auto id : cells[cell / CELLS_X][cell % CELLS_X].monsterIndexes)
            if (id < actors.Size() && actors.At(id).hp > 0)
                members.push_back(id);
        std::sort(members.begin(), members.end());
    }

    bool MonsterDeltaTracker::BuildCell(PacketWriter& writer, size_t cell, uint16_t zoneID) {
        const auto& before = previousMembers[cell];
        const auto& after = currentMembers[cell];
        for (auto id : before) {
            if (!std::binary_search(after.begin(), after.end(), id) && !WriteLeave(writer, cell, id))
                return false;
        }
        for (auto id : after) {
            const auto& actor = actors.At(id);
            if (!std::binary_search(before.begin(), before.end(), id) || respawned[id]) {
                if (!AcquireChunk(writer, cell) || !writer.WriteMonsterAdd(cellChunks[cell], actor, zoneID))
                    return false;
                continue;
            }
            if ((actor.dirtyBit & MonsterDirty::All) == 0 && actor.attacked == 0)
                continue;
            if (!AcquireChunk(writer, cell) || writer.WriteMonsterDeltaFields(cellChunks[cell], actor) == 0)
                return false;
        }
        return true;
    }

    bool MonsterDeltaTracker::AcquireChunk(PacketWriter& writer, size_t cell) {
        if (!cellChunks[cell])
            cellChunks[cell] = writer.GetInitialChunk(true);
        return cellChunks[cell] != nullptr;
    }

    bool MonsterDeltaTracker::WriteLeave(PacketWriter& writer, size_t cell, uint16_t id) {
        if (!AcquireChunk(writer, cell))
            return false;
        if (id < actors.Size() && actors.At(id).hp == 0)
            return writer.WriteMonsterDeltaField(cellChunks[cell], id, static_cast<uint16_t>(MonsterField::Hp), int32_t{0});
        return writer.WriteMonsterDeltaField(cellChunks[cell], id, static_cast<uint16_t>(DeltaControlField::Remove), uint32_t{0});
    }
}

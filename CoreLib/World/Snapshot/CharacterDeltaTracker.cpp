module;
#include <algorithm>
#include <cstdint>
#include <memory>

module Core.World.Snapshot.CharacterDeltaTracker;

import Core.Packet.PacketWriter;
import Core.Interface.IPacket;
import Core.Packet.PacketConfig;
import Core.Packet.PacketTypes;
import Core.World.Cell;
import Core.World.Character.CharacterState;

namespace Core {
    CharacterDeltaTracker::CharacterDeltaTracker(ZoneCells& zoneCells, ZoneCharacterStorage& storage)
        : cells(zoneCells), actors(storage), headers(CellCount), cellChunks(CellCount) {
        for (size_t cell = 0; cell < CellCount; ++cell) {
            previousMembers[cell].reserve(MAX_ZONE_CAPACITY);
            currentMembers[cell].reserve(MAX_ZONE_CAPACITY);
        }
    }

    void CharacterDeltaTracker::ReleasePackets() {
        for (size_t cell = 0; cell < CellCount; ++cell) {
            headers[cell].reset();
            cellChunks[cell].reset();
        }
    }

    // 관찰자 Cell 이동의 진입·이탈은 보내지 않는다. 새로 보이는 Cell의 대상은 다음 Full로 생성된다.
    void CharacterDeltaTracker::Build(PacketWriter& writer, uint16_t zoneID, uint64_t generation) {
        ReleasePackets();
        for (size_t cell = 0; cell < CellCount; ++cell) {
            CollectMembers(cell);
            if (!BuildCell(writer, cell))
                cellChunks[cell].reset();
            if (!cells[cell / CELLS_X][cell % CELLS_X].charSessions.empty())
                headers[cell] = writer.GetDeltaHeader(zoneID, generation);
            previousMembers[cell].swap(currentMembers[cell]);
        }
    }

    void CharacterDeltaTracker::CollectMembers(size_t cell) {
        auto& members = currentMembers[cell];
        members.clear();
        for (auto session : cells[cell / CELLS_X][cell % CELLS_X].charSessions)
            if (const auto* actor = actors.Find(session))
                members.push_back(actor->zoneInternalID);
        std::sort(members.begin(), members.end());
    }

    bool CharacterDeltaTracker::BuildCell(PacketWriter& writer, size_t cell) {
        const auto& before = previousMembers[cell];
        const auto& after = currentMembers[cell];
        for (auto id : before) {
            if (!std::binary_search(after.begin(), after.end(), id) && !WriteRemove(writer, cell, id))
                return false;
        }
        for (auto id : after) {
            if (!std::binary_search(before.begin(), before.end(), id)) {
                if (!WriteAdd(writer, cell, id))
                    return false;
                continue;
            }
            const auto* actor = actors.FindByInternalID(id);
            if (!actor || (actor->dirtyBit & CharacterDirty::All) == 0)
                continue;
            if (!AcquireChunk(writer, cell) || writer.WriteCharacterDeltaFields(cellChunks[cell], *actor) == 0)
                return false;
        }
        return true;
    }

    bool CharacterDeltaTracker::AcquireChunk(PacketWriter& writer, size_t cell) {
        if (!cellChunks[cell])
            cellChunks[cell] = writer.GetInitialChunk(true);
        return cellChunks[cell] != nullptr;
    }

    bool CharacterDeltaTracker::WriteAdd(PacketWriter& writer, size_t cell, uint32_t id) {
        const auto* actor = actors.FindByInternalID(id);
        return actor && AcquireChunk(writer, cell) && writer.WriteCharacterAdd(cellChunks[cell], *actor);
    }

    bool CharacterDeltaTracker::WriteRemove(PacketWriter& writer, size_t cell, uint32_t id) {
        return AcquireChunk(writer, cell) &&
            writer.WriteDeltaField(cellChunks[cell], id, static_cast<uint16_t>(DeltaControlField::Remove), uint32_t{0});
    }
}

module;
#include <array>
#include <memory>
#include <vector>

export module Core.World.Snapshot.CharacterDeltaTracker;

import Core.World.Storage.ZoneCharacterStorage;
import Core.Interface.IPacket;
import Core.Packet.PacketWriter;
import Core.World.Cell;

export namespace Core {
    class CharacterDeltaTracker {
        static constexpr size_t CellCount = CELLS_X * CELLS_Y;
        ZoneCells& cells;
        ZoneCharacterStorage& actors;
        std::array<std::vector<uint32_t>, CellCount> previousMembers, currentMembers;
        std::vector<std::shared_ptr<IPacket>> headers, cellChunks;

        void CollectMembers(size_t cell);
        bool BuildCell(PacketWriter& writer, size_t cell);
        bool AcquireChunk(PacketWriter& writer, size_t cell);
        bool WriteAdd(PacketWriter& writer, size_t cell, uint32_t id);
        bool WriteRemove(PacketWriter& writer, size_t cell, uint32_t id);

    public:
        CharacterDeltaTracker(ZoneCells& zoneCells, ZoneCharacterStorage& storage);
        void Build(PacketWriter& writer, uint16_t zoneID, uint64_t generation);
        void ReleasePackets();
        const auto& Headers() const { return headers; }
        const auto& CellChunks() const { return cellChunks; }
    };
}

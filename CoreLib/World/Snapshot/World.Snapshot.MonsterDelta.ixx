module;

export module Core.World.Snapshot.MonsterDelta;
import <array>;
import <memory>;
import <vector>;

import Core.World.Storage.Monster;
import Core.Interface.IPacket;
import Core.Packet.Writer;
import Core.Packet.Config;
import Core.World.Cell;
import Core.World.Storage.Character;

export namespace Core {
    class MonsterDeltaTracker {
    public:
        MonsterDeltaTracker(ZoneCells& zoneCells, ZoneMonsterStorage& storage);
        void Build(PacketWriter& writer, uint16_t zoneID, uint64_t generation);
        void ReleasePackets();
        const auto& Headers() const { return headers; }
        const auto& CellChunks() const { return cellChunks; }
        void MarkRespawn(uint16_t id) { if (id < respawned.size()) respawned[id] = true; }

    private:
        static constexpr size_t CellCount = CELLS_X * CELLS_Y;
        ZoneCells& cells;
        ZoneMonsterStorage& actors;
        std::array<std::vector<uint16_t>, CellCount> previousMembers, currentMembers;
        std::vector<std::shared_ptr<IPacket>> headers, cellChunks;
        std::array<bool, MAX_MONSTER_COUNT> respawned{};

        void CollectMembers(size_t cell);
        bool BuildCell(PacketWriter& writer, size_t cell, uint16_t zoneID);
        bool AcquireChunk(PacketWriter& writer, size_t cell);
        bool WriteLeave(PacketWriter& writer, size_t cell, uint16_t id);
    };
}

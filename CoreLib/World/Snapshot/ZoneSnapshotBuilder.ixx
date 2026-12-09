module;
#include <cstdint>
#include <memory>
#include <vector>

export module Core.World.Snapshot.ZoneSnapshotBuilder;

import Core.Interface.IPacket;
import Core.Packet.PacketWriter;
import Core.World.Snapshot.BroadcastThreadPool;
import Core.World.Character.CharacterState;
import Core.World.Monster.MonsterState;
import Core.World.Cell;

export namespace Core {
    // One snapshot's Cell packets. Used only by the owning Zone worker.
    class ZoneSnapshotBuilder {
    public:
        enum class Kind {
            CharacterFull,
            MonsterFull,
            Action,
        };

        ZoneSnapshotBuilder(PacketWriter& packetWriter, BroadcastThreadPool& broadcastPool,
            uint16_t zoneID, uint64_t generation, Kind kind);

        bool HasCell(int cellIndex) const;
        bool AppendCharacterFull(int cellIndex, const CharacterState& character);
        bool AppendMonsterFull(int cellIndex, const MonsterState& monster);
        bool AppendAction(int cellIndex, const ActionResult& action);
        void DiscardCell(int cellIndex);
        void Publish();

    private:
        PacketWriter& writer;
        BroadcastThreadPool& broadcast;
        uint16_t m_zoneID;
        std::vector<std::shared_ptr<IPacket>> m_chunks;
        std::vector<std::shared_ptr<IPacket>> m_headers;

        std::shared_ptr<IPacket> CreateHeader(Kind kind, uint64_t generation);
    };
}

module;
#include <cstdint>

export module Core.World.Snapshot.Publisher:Builder;
import <memory>;
import <vector>;

import Core.Interface.IPacket;
import Core.Packet.Writer;
import Core.World.Snapshot.BroadcastThreadPool;
import Core.World.Character.State;
import Core.World.Monster.State;
import Core.World.Cell;

namespace Core {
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

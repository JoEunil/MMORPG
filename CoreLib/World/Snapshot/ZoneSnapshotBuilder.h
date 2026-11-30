#pragma once
#include <cstdint>
#include <memory>
#include <vector>

namespace Core {
    class IPacket;
    class PacketWriter;
    class BroadcastThreadPool;
    struct CharacterState;
    struct MonsterState;
    struct ActionResult;

    // One snapshot's Cell packets. Used only by the owning Zone worker.
    class ZoneSnapshotBuilder {
    public:
        enum class Kind {
            CharacterDelta,
            CharacterFull,
            MonsterDelta,
            MonsterFull,
            Action,
        };

        ZoneSnapshotBuilder(PacketWriter& packetWriter, BroadcastThreadPool& broadcastPool,
            uint16_t zoneID, uint64_t generation, Kind kind);

        bool HasCell(int cellIndex) const;
        bool AcquiredAllCells() const { return m_acquiredAllCells; }
        int AppendCharacterDelta(int cellIndex, const CharacterState& character);
        bool AppendCharacterFull(int cellIndex, const CharacterState& character);
        int AppendMonsterDelta(int cellIndex, const MonsterState& monster);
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
        bool m_acquiredAllCells = true;

        std::shared_ptr<IPacket> CreateHeader(Kind kind, uint64_t generation);
    };
}

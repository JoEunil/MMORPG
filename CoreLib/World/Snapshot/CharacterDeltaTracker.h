#pragma once
#include "../Storage/ZoneCharacterStorage.h"
#include <array>
#include <memory>
#include <utility>
#include <vector>

namespace Core {
    class IPacket;
    class PacketWriter;

    class CharacterDeltaTracker {
        static constexpr size_t CellCount = CELLS_X * CELLS_Y;
        static constexpr size_t MaxBatches = CellCount * (CellCount + 1);
        ZoneCells& cells;
        ZoneCharacterStorage& actors;
        std::array<std::vector<uint32_t>, CellCount> previousMembers, currentMembers;
        std::array<std::vector<uint64_t>, CellCount> recipients;
        std::vector<std::pair<uint64_t, uint16_t>> previousRecipientCells;
        std::array<uint16_t, MAX_ZONE_CAPACITY> oldRecipientCells{};
        std::array<std::shared_ptr<IPacket>, CellCount> cellChunks, entryChunks, exitChunks;
        std::vector<std::shared_ptr<IPacket>> headers;
        std::vector<uint16_t> recipientCells, previousCells, recipientOffsets;
        std::vector<uint64_t> recipientSessions;

    public:
        CharacterDeltaTracker(ZoneCells& zoneCells, ZoneCharacterStorage& storage);
        void Build(PacketWriter& writer, uint16_t zoneID, uint64_t generation);
        void ReleasePackets();
        const auto& Headers() const { return headers; }
        const auto& CellChunks() const { return cellChunks; }
        const auto& EntryChunks() const { return entryChunks; }
        const auto& ExitChunks() const { return exitChunks; }
        const auto& RecipientCells() const { return recipientCells; }
        const auto& PreviousCells() const { return previousCells; }
        const auto& RecipientSessions() const { return recipientSessions; }
        const auto& RecipientOffsets() const { return recipientOffsets; }
    };
}

#pragma once
#include "ZoneState.h"

namespace Core {
    // Internal lifecycle behavior over ZoneState's state; all calls run on its Zone worker.
    class ZoneState::CharacterLifecycle {
        ZoneState& zone;

        std::optional<uint32_t> ValidateCharacterEntry(uint64_t sessionID, const CharacterState& state) const;
        CharacterState PrepareCharacterForEntry(uint64_t sessionID, uint32_t internalID, const CharacterState& state) const;
        bool AdmitZoneTransfer(const ZoneTransfer& transfer);
        bool RestoreZoneTransfer(const CharacterState& original);

    public:
        explicit CharacterLifecycle(ZoneState& state) : zone(state) {}

        uint32_t ImmigrateChar(uint64_t sessionID, const CharacterState& state);
        bool AdmitLobbyCharacter(uint64_t sessionID, CharacterState incoming, ZoneChangeResult& result);
        bool DescribeOrRespawnInTown(uint64_t sessionID, uint64_t characterID, bool replay, ZoneChangeResult& result);
        bool StartRespawnTransfer(uint64_t sessionID, uint64_t characterID, uint64_t ownershipEpoch, IZoneTransfer& transfer);
        bool TryStartZoneTransfer(uint16_t destination, const std::shared_ptr<ZoneTransfer>& transfer, IZoneTransfer& requests);
        bool TryResolveZoneTransfer(const ZoneTransfer& transfer, bool returning, ZoneChangeResult& result);
        bool DescribeZoneChange(uint64_t sessionID, uint64_t chatID, uint64_t ownershipEpoch, ZoneChangeResult& result);
        bool EmigrateChar(uint64_t sessionID, CharacterState& out);
        bool TakeCharacter(CharacterState& out);
    };
}

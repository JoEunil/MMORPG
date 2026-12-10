module;
#include <cstdint>

export module Core.World.Character.CharacterLifecycle;
import <atomic>;
import <memory>;
import <new>;
import <optional>;

import Core.World.Storage.ZoneCharacterStorage;
import Core.World.Session.SessionManager.ISessionZoneTransfer;
import Core.World.Runtime.ZoneEventRouter.IZoneTransfer;
import Core.World.Session.ZoneTransfer;
import Core.World.Session.ZoneChangeResult;
import Core.World.Cell;
import Core.World.Character.CharacterState;

export namespace Core {
    class CharacterLifecycle {
        const ZoneArea& area;
        ZoneCells& cells;
        ZoneCharacterStorage& characters;
        const uint16_t zoneID;
        uint64_t generation = 0; // Advanced only after a successful registration.
        alignas(std::hardware_destructive_interference_size) std::atomic<uint32_t> internalIdGenerator = 1;
        inline static ISessionZoneTransfer* sessionTransfers = nullptr;

        std::optional<uint32_t> ValidateCharacterEntry(uint64_t sessionID, const CharacterState& state) const;
        CharacterState PrepareCharacterForEntry(uint64_t sessionID, uint32_t internalID, const CharacterState& state) const;
        bool AdmitZoneTransfer(const ZoneTransfer& transfer);
        bool RestoreZoneTransfer(const CharacterState& original);

    public:
        CharacterLifecycle(const ZoneArea& zoneArea, ZoneCells& zoneCells, ZoneCharacterStorage& storage, uint16_t id)
            : area(zoneArea), cells(zoneCells), characters(storage), zoneID(id) {}
        static void Initialize(ISessionZoneTransfer& transfers) { sessionTransfers = &transfers; }
        static bool IsReady() { return sessionTransfers != nullptr; }
        uint64_t GetGeneration() const { return generation; }
        void UpdateProfileVersion(uint64_t sessionID, uint32_t profileID, uint32_t version);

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

module;
#include <cstdint>

export module Core.World.Session.ZoneTransfer;

export import Core.World.Character.CharacterState;

export namespace Core {
    struct ZoneTransfer {
        enum class Kind {
            Movement,
            Respawn
        };

        CharacterState character{};
        uint64_t ownershipEpoch = 0;
        uint16_t sourceZoneID = 0;
        uint8_t dir = 0;
        uint8_t skillSlot = 0;
        float x = 0, y = 0, moveBudget = 0, aimAngle = 0;
        Kind kind = Kind::Movement;
        bool IsRespawn() const { return kind == Kind::Respawn; }
    };
}

module;

#include <cstdint>

module Core.World.Character.CharacterParryProcessor;

import Core.Packet.PacketTypes;
import Core.Data.SkillData;

namespace Core {
    ParryResponseBody CharacterParryProcessor::Process(uint64_t sessionID, const ParryRequestBody& request) {
        ParryResponseBody result{
            .requestID = request.requestID,
            .ownershipEpoch = request.ownershipEpoch,
            .status = static_cast<uint8_t>(ParryStatus::Unavailable),
            .windowRemainingTicks = 0,
            .cooldownRemainingTicks = 0
        };
        auto* member = characters.Find(sessionID);
        if (!member)
            return result;

        auto& character = *member;
        if (character.hp <= 0)
            result.status = static_cast<uint8_t>(ParryStatus::Dead);
        else if (character.parryCooldownTicks != 0)
            result.status = static_cast<uint8_t>(ParryStatus::Cooldown);
        else {
            character.parryWindowTicks = Data::parryWindowTicks;
            character.parryCooldownTicks = Data::parryCooldownTicks;
            result.status = static_cast<uint8_t>(ParryStatus::Accepted);
            cells[character.cellY][character.cellX].actionResults.push_back(
                {0, character.zoneInternalID, 0, Data::parrySkillSlot, character.dir, character.x, character.y, Data::parrySkillID, 0,
                    character.dir == 0   ? 0.0f
                    : character.dir == 1 ? 180.0f
                    : character.dir == 2 ? 270.0f
                                         : 90.0f});
        }
        if (result.status == static_cast<uint8_t>(ParryStatus::Accepted) || result.status == static_cast<uint8_t>(ParryStatus::Cooldown)) {
            result.windowRemainingTicks = character.parryWindowTicks;
            result.cooldownRemainingTicks = character.parryCooldownTicks;
        }
        return result;
    }
}

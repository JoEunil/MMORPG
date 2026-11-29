#include "pch.h"
#include "ZoneCharacterLifecycle.h"

#include "Interface/IZoneTransfer.h"
#include "ZoneChangeResult.h"
#include "WorldMap.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Core {
    namespace {
        static_assert(TOWN_ZONE_ID == 1 && TOWN_SPAWN_X >= 0 && TOWN_SPAWN_X <= ZONE_SIZE && TOWN_SPAWN_Y >= 0 && TOWN_SPAWN_Y <= ZONE_SIZE,
            "Town respawn must remain inside Zone 1.");
        constexpr uint32_t RESPAWN_DIRTY_FIELDS = 0x1C3; // hp, mp, direction, x and y
    }

    uint32_t ZoneState::CharacterLifecycle::ImmigrateChar(uint64_t sessionID, const CharacterState& state) {
        const auto id = ValidateCharacterEntry(sessionID, state);
        if (!id)
            return INVALID_ZONE_INTERNAL_ID;
        try {
            if (!zone.m_characters.Register(PrepareCharacterForEntry(sessionID, *id, state)))
                return INVALID_ZONE_INTERNAL_ID;
        } catch (const std::bad_alloc&) {
            return INVALID_ZONE_INTERNAL_ID;
        }
        zone.m_internalIdGenerator.store(*id + 1, std::memory_order_relaxed);
        ++zone.m_generation;
        return *id;
    }

    std::optional<uint32_t> ZoneState::CharacterLifecycle::ValidateCharacterEntry(uint64_t sessionID, const CharacterState& state) const {
        if (zone.m_characters.Size() >= MAX_ZONE_CAPACITY || zone.m_characters.ContainsSession(sessionID) || zone.m_generation == (std::numeric_limits<uint64_t>::max)() ||
            !std::isfinite(state.x) || !std::isfinite(state.y) || state.x < zone.m_area.x_min || state.x > zone.m_area.x_max || state.y < zone.m_area.y_min ||
            state.y > zone.m_area.y_max || !WorldMap::CanTraverse(state.x, state.y, state.x, state.y))
            return std::nullopt;
        if (!state.skillSlot.empty() && state.skillSlot.size() < 3)
            return std::nullopt;
        const uint32_t id = zone.m_internalIdGenerator.load(std::memory_order_relaxed);
        if (id == INVALID_ZONE_INTERNAL_ID || id >= MAX_ZONE_INTERNAL_ID || zone.m_characters.ContainsInternalID(id))
            return std::nullopt;
        return id;
    }

    CharacterState ZoneState::CharacterLifecycle::PrepareCharacterForEntry(uint64_t sessionID, uint32_t internalID, const CharacterState& state) const {
        CharacterState incoming = state;
        incoming.sessionID = sessionID;
        incoming.zoneInternalID = internalID;
        incoming.lastZone = zone.m_zoneID;
        incoming.dirtyBit = 0;
        incoming.parryWindowTicks = 0;
        if (incoming.skillSlot.empty())
            incoming.skillSlot = {{0, 0}, {1, 0}, {2, 0}};
        else if (incoming.skillSlot.size() > 3)
            incoming.skillSlot.resize(3);
        incoming.skillSlotCnt = 3;
        return incoming;
    }

    bool ZoneState::CharacterLifecycle::AdmitLobbyCharacter(uint64_t sessionID, CharacterState incoming, ZoneChangeResult& result) {
        if (!std::isfinite(incoming.x) || !std::isfinite(incoming.y))
            return false; // Corrupt coordinates are not a map-version relocation.
        if (incoming.x < zone.m_area.x_min || incoming.x > zone.m_area.x_max || incoming.y < zone.m_area.y_min || incoming.y > zone.m_area.y_max ||
            !WorldMap::CanTraverse(incoming.x, incoming.y, incoming.x, incoming.y)) {
            // Saved coordinates can become invalid after a fixed-map revision. Relocate only
            // on lobby entry; live Zone transfers must still prove their existing position.
            incoming.x = zone.m_area.x_min + TRANSITION_BUFFER + 10.0f;
            incoming.y = zone.m_area.y_min + TRANSITION_BUFFER + 10.0f;
            if (!WorldMap::CanTraverse(incoming.x, incoming.y, incoming.x, incoming.y)) {
                const auto& safeArea = zone.m_cells[0][0].area;
                const int firstX = (std::max)(0, static_cast<int>(std::floor((safeArea.x_min - WorldMap::OriginX) / WorldMap::TileSize)));
                const int firstY = (std::max)(0, static_cast<int>(std::floor((safeArea.y_min - WorldMap::OriginY) / WorldMap::TileSize)));
                const int lastX = (std::min)(WorldMap::Width - 1, static_cast<int>(std::floor((safeArea.x_max - WorldMap::OriginX) / WorldMap::TileSize)));
                const int lastY = (std::min)(WorldMap::Height - 1, static_cast<int>(std::floor((safeArea.y_max - WorldMap::OriginY) / WorldMap::TileSize)));
                bool found = false;
                for (int y = firstY; y <= lastY && !found; ++y) {
                    for (int x = firstX; x <= lastX; ++x) {
                        const float safeX = WorldMap::OriginX + (x + 0.5f) * WorldMap::TileSize;
                        const float safeY = WorldMap::OriginY + (y + 0.5f) * WorldMap::TileSize;
                        if (safeX < safeArea.x_min || safeX > safeArea.x_max || safeY < safeArea.y_min || safeY > safeArea.y_max ||
                            !WorldMap::CanTraverse(safeX, safeY, safeX, safeY))
                            continue;
                        incoming.x = safeX;
                        incoming.y = safeY;
                        found = true;
                        break;
                    }
                }
                if (!found)
                    return false; // The original lobby row and session are still intact.
            }
        }
        if (ImmigrateChar(sessionID, incoming) == INVALID_ZONE_INTERNAL_ID)
            return false;
        const auto& entered = zone.m_characters.Last();
        result = {zone.m_zoneID, 0, entered.zoneInternalID, entered.x, entered.y, zone.m_generation};
        return true;
    }

    bool ZoneState::CharacterLifecycle::DescribeOrRespawnInTown(uint64_t sessionID, uint64_t characterID, bool replay, ZoneChangeResult& result) {
        if (!WorldMap::CanTraverse(TOWN_SPAWN_X, TOWN_SPAWN_Y, TOWN_SPAWN_X, TOWN_SPAWN_Y))
            return false;
        auto* member = zone.FindCharacter(sessionID);
        if (!member)
            return false;

        auto& character = *member;
        if (character.characterID != characterID)
            return false;
        if (replay) {
            if (character.hp <= 0 || character.hp != character.maxHp || character.mp != character.maxMp || character.x != TOWN_SPAWN_X ||
                character.y != TOWN_SPAWN_Y)
                return false;
        } else {
            if (character.hp != 0 || character.maxHp <= 0 || character.maxMp < 0)
                return false;

            const auto [x, y] = GetCell(TOWN_SPAWN_X, TOWN_SPAWN_Y, zone.m_area);
            auto& destination = zone.m_cells[y][x];
            const bool movedCell = character.cellX != x || character.cellY != y;
            try {
                if (movedCell)
                    destination.charSessions.reserve(destination.charSessions.size() + 1);
                destination.dirtyChar.reserve(destination.dirtyChar.size() + 1);
            } catch (const std::bad_alloc&) {
                return false;
            }
            zone.m_characters.ClearEffects(sessionID, character.zoneInternalID);
            if (movedCell)
                zone.m_characters.RemoveFromCell(character);
            character.parryWindowTicks = 0;
            character.hp = character.maxHp;
            character.mp = character.maxMp;
            character.x = TOWN_SPAWN_X;
            character.y = TOWN_SPAWN_Y;
            character.dir = 0;
            character.moveBudget = 0.0f;
            character.dirtyBit |= RESPAWN_DIRTY_FIELDS;
            if (movedCell)
                zone.m_characters.AddToCell(character, x, y);
            destination.dirtyChar.push_back(character.zoneInternalID);
        }
        result = {zone.m_zoneID, 0, character.zoneInternalID, character.x, character.y, zone.m_generation};
        return true;
    }

    bool ZoneState::CharacterLifecycle::StartRespawnTransfer(uint64_t sessionID, uint64_t characterID, uint64_t ownershipEpoch, IZoneTransfer& zoneTransfer) {
        if (!WorldMap::CanTraverse(TOWN_SPAWN_X, TOWN_SPAWN_Y, TOWN_SPAWN_X, TOWN_SPAWN_Y))
            return false;
        auto* member = zone.FindCharacter(sessionID);
        if (!member)
            return false;
        const auto& character = *member;
        if (character.characterID != characterID || character.hp != 0 || character.maxHp <= 0 || character.maxMp < 0)
            return false;

        auto transfer = std::make_shared<ZoneTransfer>();
        transfer->character = character;
        transfer->ownershipEpoch = ownershipEpoch;
        transfer->sourceZoneID = zone.m_zoneID;
        transfer->kind = ZoneTransfer::Kind::Respawn;
        transfer->x = TOWN_SPAWN_X;
        transfer->y = TOWN_SPAWN_Y;
        return TryStartZoneTransfer(TOWN_ZONE_ID, transfer, zoneTransfer);
    }

    bool ZoneState::CharacterLifecycle::TryStartZoneTransfer(uint16_t destination, const std::shared_ptr<ZoneTransfer>& transfer, IZoneTransfer& zoneTransfer) {
        // Register the pending state before the destination worker can consume the event.
        if (!zone.sessionTransfers->BeginZoneTransfer(transfer))
            return false;
        const auto sessionID = transfer->character.sessionID;
        if (zoneTransfer.TryEnqueueTransfer(destination, transfer)) {
            zone.m_characters.Remove(sessionID);
            return true;
        }
        zone.sessionTransfers->CancelZoneTransfer(transfer);
        // Preserve a rename that reached the pending record before enqueue failed.
        zone.UpdateProfileVersion(sessionID, transfer->character.profileId, transfer->character.profileVersion);
        return false;
    }

    bool ZoneState::CharacterLifecycle::TryResolveZoneTransfer(const ZoneTransfer& transfer, bool returning, ZoneChangeResult& result) {
        try {
            if (returning)
                return RestoreZoneTransfer(transfer.character);
            if (!AdmitZoneTransfer(transfer))
                return false;
        } catch (const std::bad_alloc&) {
            return false;
        }

        const auto& entered = zone.m_characters.Last();
        result = {zone.m_zoneID, 0, entered.zoneInternalID, entered.x, entered.y, zone.m_generation};
        return true;
    }

    bool ZoneState::CharacterLifecycle::AdmitZoneTransfer(const ZoneTransfer& transfer) {
        CharacterState incoming = transfer.character;
        incoming.x = transfer.x;
        incoming.y = transfer.y;
        incoming.dir = transfer.dir;
        incoming.moveBudget = transfer.moveBudget;
        if (!transfer.IsRespawn())
            return ImmigrateChar(incoming.sessionID, incoming) != INVALID_ZONE_INTERNAL_ID;

        incoming.hp = incoming.maxHp;
        incoming.mp = incoming.maxMp;
        const auto [x, y] = GetCell(incoming.x, incoming.y, zone.m_area);
        auto& dirty = zone.m_cells[y][x].dirtyChar;
        dirty.reserve(dirty.size() + 1);
        if (ImmigrateChar(incoming.sessionID, incoming) == INVALID_ZONE_INTERNAL_ID)
            return false;
        auto& entered = zone.m_characters.Last();
        entered.dirtyBit = RESPAWN_DIRTY_FIELDS;
        dirty.push_back(entered.zoneInternalID);
        return true;
    }

    bool ZoneState::CharacterLifecycle::RestoreZoneTransfer(const CharacterState& original) {
        CharacterState incoming = original;
        return zone.m_characters.Register(std::move(incoming));
    }

    bool ZoneState::CharacterLifecycle::EmigrateChar(uint64_t sessionID, CharacterState& out) {
        const auto* character = zone.FindCharacter(sessionID);
        if (!character)
            return false;
        out = *character;
        zone.m_characters.Remove(sessionID);
        return true;
    }

    bool ZoneState::CharacterLifecycle::TakeCharacter(CharacterState& out) {
        if (zone.m_characters.Empty())
            return false;
        out = zone.m_characters.Last();
        zone.m_characters.Remove(out.sessionID);
        return true;
    }

    bool ZoneState::CharacterLifecycle::DescribeZoneChange(uint64_t sessionID, uint64_t chatID, uint64_t ownershipEpoch, ZoneChangeResult& result) {
        auto* member = zone.FindCharacter(sessionID);
        if (!member)
            return false;
        const auto& character = *member;
        result = {zone.m_zoneID, chatID, character.zoneInternalID, character.x, character.y, zone.m_generation, ownershipEpoch};
        return true;
    }
}

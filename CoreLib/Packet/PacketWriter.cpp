module;
#include <cstring>
#include <cstddef>
#include <cstdint>

module Core.Packet.PacketWriter;
import <bit>;
import <limits>;
import <type_traits>;
import <string>;
import <memory>;

import Core.Data.HuntingZone;
import Core.Interface.IPacket;
import Core.Packet.PacketConfig;
import Core.LoggerGlobal;
import Core.World.Session.ZoneChangeResult;
import Core.World.Character.CharacterState;
import Core.World.Monster.MonsterState;
import Core.World.Cell;
import Core.Config;
import Core.Data.MonsterData;
import Core.Interface.ProfileEntry;
import Core.Packet.PacketHeader;

namespace Core {
    void PacketWriter::Initialize(IPacketPoolManager* poolManager) {
        packetPoolManager = poolManager;
    }

    bool PacketWriter::IsReady() const {
        if (packetPoolManager == nullptr) {
            sysLogger->LogError("PacketWriter", "packetPoolManager not initialized", {{"func", __func__}});
            return false;
        }
        return true;
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::AcquireUniquePacket(PacketPoolType type) {
        auto packet = packetPoolManager->AcquireUnique(type);
        if (!packet)
            return nullptr;
        packet->Clear();
        return packet;
    }

    std::shared_ptr<IPacket> PacketWriter::AcquireSharedPacket(PacketPoolType type) {
        auto packet = packetPoolManager->Acquire(type);
        if (!packet)
            return nullptr;
        packet->Clear();
        return packet;
    }

    template<typename T>
    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteFixedPacket(OP opcode, uint8_t flags, const T& body) {
        auto packet = AcquireUniquePacket(PacketPoolType::Normal);
        if (!packet)
            return nullptr;

        InitializePacketHeader<T>(*packet, opcode, flags)->body = body;
        return packet;
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteItemUseResponse(const ItemUseResponseBody& body) {
        return WriteFixedPacket(OP::ITEM_USE_RES, 0, body);
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteParryResponse(const ParryResponseBody& body) {
        return WriteFixedPacket(OP::PARRY_RES, FLAG_SIMULATION, body);
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteItemReward(const ItemRewardBody& body) {
        return WriteFixedPacket(OP::ITEM_REWARD, 0, body);
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteGoldReward(uint8_t status) {
        return WriteFixedPacket(OP::GOLD_REWARD, 0, status);
    }

    std::unique_ptr<IPacket, PacketDeleter>  PacketWriter::WriteAuthResponse(uint8_t resStatus) {
        return WriteFixedPacket(OP::AUTH_RESPONSE, 0, AuthResponseBody{.resStatus = resStatus});
    }

    std::unique_ptr<IPacket, PacketDeleter>  PacketWriter::WriteCharacterListResponse(const MsgCharacterListResBody* body) {
        auto packetPtr = AcquireUniquePacket(PacketPoolType::Big);
        if (packetPtr == nullptr) {
            return nullptr;
        }
        auto* packet = InitializePacketHeader<CharacterListResponseBody>(*packetPtr, OP::CHARACTER_LIST_RESPONSE, 0);
        packet->body.resStatus = body->resStatus;
        packet->body.count = body->count;
        for (int i = 0; i < body->count; i++)
        {
            packet->body.characters[i].characterID = body->characters[i].characterID;
            packet->body.characters[i].level = body->characters[i].level;
            std::memcpy(packet->body.characters[i].name, body->characters[i].name, MAX_CHARNAME_LEN);
        }
        return packetPtr;
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteEnterWorldResponse(const MsgCharacterStateResBody* body) {
        auto packetPtr = AcquireUniquePacket(PacketPoolType::Normal);
        if (packetPtr == nullptr) {
            return nullptr;
        }
        auto* packet = InitializePacketHeader<EnterWorldResponseBody>(*packetPtr, OP::ENTER_WORLD_RESPONSE, 0);
        packet->body.resStatus = body->resStatus;
        std::memcpy(packet->body.name, body->name, sizeof(packet->body.name));
        packet->body.currentZone = body->currentZone;
        packet->body.hp = body->hp;
        packet->body.mp = body->mp;
        packet->body.maxHp = body->maxHp;
        packet->body.maxMp = body->maxMp;
        packet->body.attack = body->attack;
        packet->body.exp = body->exp;
        packet->body.level = body->level;
        packet->body.dir = body->dir;
        packet->body.startX = body->startX;
        packet->body.startY = body->startY;
        return packetPtr;
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteInventoryResponse(const MsgInventoryResBody* body) {
        auto packetPtr = AcquireUniquePacket(PacketPoolType::Normal);
        if (packetPtr == nullptr) {
            return nullptr;
        }

        auto* packet = InitializePacketHeader<InventoryResBody>(*packetPtr, OP::INVENTORY_RES, 0);
        packet->body = {};
        packet->body.resStatus = body->itemCount > MAX_INVENTORY_ITEMS ? RES_STATUS::FAILED : body->resStatus;
        if (packet->body.resStatus != RES_STATUS::SUCCESS)
            return packetPtr;

        packet->body.itemCount = body->itemCount;
        for (int i = 0; i < body->itemCount; i++)
        {
            packet->body.items[i].itemID = body->items[i].itemID;
            packet->body.items[i].quantity = body->items[i].quantity;
            packet->body.items[i].slot = body->items[i].slot;
        }

        return packetPtr;
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteInventoryUpdateResponse(const MsgInventoryUpdateResBody* body) {
        return WriteFixedPacket(OP::INVENTORY_UPDATE_RES, 0,
            InventoryUpdateResBody{
                .resStatus = body->resStatus,
                .itemID = body->itemID,
                .itemQuantity = body->itemQuantity,
                .slot = body->slot
            });
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::GetChatWhisperPacket(uint64_t sender, uint32_t senderProfileId, const std::string& message) {
        if (message.size() > std::numeric_limits<uint16_t>::max())
            return nullptr;

        constexpr auto headerLength = sizeof(PacketStruct<ChatWhisperBody>);
        const auto length = static_cast<uint32_t>(headerLength + message.size());
        auto packetPtr = AcquireUniquePacket(PacketPoolType::Normal);
        if (!packetPtr || length > packetPtr->GetCapacity()) {
            packetPtr.reset();
            packetPtr = AcquireUniquePacket(PacketPoolType::Big);
        }
        if (!packetPtr || length > packetPtr->GetCapacity())
            return nullptr;

        auto* packet = InitializePacketHeader<ChatWhisperBody>(*packetPtr, OP::CHAT_WHISPER, 0, length);
        packet->body.senderProfileId = senderProfileId;
        packet->body.senderChatID = sender;
        packet->body.messageLen = static_cast<uint16_t>(message.size());
        std::memcpy(packetPtr->GetBuffer() + headerLength, message.data(), message.size());
        return packetPtr;
    }

    std::shared_ptr<IPacket> PacketWriter::GetInitialChatBatchPacket(CHAT_SCOPE scope) {
        auto packetPtr = AcquireSharedPacket(PacketPoolType::Big);
        if (!packetPtr || packetPtr->GetCapacity() < sizeof(PacketStruct<ChatBatchNotifyBody>))
            return nullptr;
        auto* packet = InitializePacketHeader<ChatBatchNotifyBody>(*packetPtr, OP::CHAT_BROADCAST, 0);
        packet->body = {};
        packet->body.scope = scope;
        return packetPtr;
    }

    uint16_t PacketWriter::WriteChatBatchPacketField(std::shared_ptr<IPacket> packetPtr, uint64_t sender, uint32_t senderProfileId, const std::string& message) {
        auto* packet = reinterpret_cast<PacketStruct<ChatBatchNotifyBody>*>(packetPtr->GetBuffer());
        const auto payloadOffset = sizeof(PacketStruct<ChatBatchNotifyBody>) + packet->body.totalMessageLength;
        if (packet->body.chatCnt >= MAX_CHAT_PACKET
            || message.size() > static_cast<size_t>(std::numeric_limits<uint16_t>::max() - packet->body.totalMessageLength)
            || payloadOffset + message.size() > packetPtr->GetCapacity())
            return 0;

        const auto messageLength = static_cast<uint16_t>(message.size());
        std::memcpy(packetPtr->GetBuffer() + payloadOffset, message.data(), messageLength);

        packet->body.entities[packet->body.chatCnt].senderChatID = sender;
        packet->body.entities[packet->body.chatCnt].offset = packet->body.totalMessageLength;
        packet->body.entities[packet->body.chatCnt].messageLength = messageLength;
        packet->body.entities[packet->body.chatCnt].senderProfileId = senderProfileId;
        packet->body.chatCnt++;
        packet->body.totalMessageLength += messageLength;
        packet->header.length = static_cast<uint32_t>(payloadOffset + messageLength);
        packetPtr->SetLength(packet->header.length);
        return packet->body.chatCnt;
    }

    namespace {
        bool CanWriteDelta(const std::shared_ptr<IPacket>& packet, size_t count, size_t fieldSize) {
            return packet && packet->GetCount() + count <= std::numeric_limits<uint16_t>::max() &&
                static_cast<size_t>(packet->GetLength()) + count * fieldSize <= packet->GetCapacity();
        }

        template<typename T>
            requires (sizeof(T) <= sizeof(uint32_t))
        constexpr uint32_t ToFieldValue(T value) {
            static_assert(std::endian::native == std::endian::little);
            if constexpr (sizeof(T) == sizeof(uint32_t)) {
				return std::bit_cast<uint32_t>(value); // float은 make_unsigned_t가 없어서 4바이트는 bit_cast로 처리
            } else {
                return std::bit_cast<std::make_unsigned_t<T>>(value);
            }
        }

        struct CharacterFieldEntry {
            uint32_t dirty;
            CharacterField id;
            uint32_t (*read)(const CharacterState&);
        };

        constexpr CharacterFieldEntry CharacterFields[] = {
            {CharacterDirty::Hp, CharacterField::Hp, [](const CharacterState& s) { return ToFieldValue(s.hp); }},
            {CharacterDirty::Mp, CharacterField::Mp, [](const CharacterState& s) { return ToFieldValue(s.mp); }},
            {CharacterDirty::MaxHp, CharacterField::MaxHp, [](const CharacterState& s) { return ToFieldValue(s.maxHp); }},
            {CharacterDirty::MaxMp, CharacterField::MaxMp, [](const CharacterState& s) { return ToFieldValue(s.maxMp); }},
            {CharacterDirty::Exp, CharacterField::Exp, [](const CharacterState& s) { return ToFieldValue(s.exp); }},
            {CharacterDirty::Level, CharacterField::Level, [](const CharacterState& s) { return ToFieldValue(s.level); }},
            {CharacterDirty::Dir, CharacterField::Dir, [](const CharacterState& s) { return ToFieldValue(s.dir); }},
            {CharacterDirty::X, CharacterField::X, [](const CharacterState& s) { return ToFieldValue(s.x); }},
            {CharacterDirty::Y, CharacterField::Y, [](const CharacterState& s) { return ToFieldValue(s.y); }},
            {CharacterDirty::ProfileVersion, CharacterField::ProfileVersion, [](const CharacterState& s) { return ToFieldValue(s.profileVersion); }},
            {0, CharacterField::ProfileId, [](const CharacterState& s) { return ToFieldValue(s.profileId); }},
        };

        struct MonsterFieldEntry {
            uint8_t dirty;
            MonsterField id;
            uint32_t (*read)(const MonsterState&, uint16_t zoneID);
        };

        constexpr MonsterFieldEntry MonsterFields[] = {
            {MonsterDirty::Hp, MonsterField::Hp, [](const MonsterState& s, uint16_t) { return ToFieldValue(s.hp); }},
            {MonsterDirty::X, MonsterField::X, [](const MonsterState& s, uint16_t) { return ToFieldValue(s.x); }},
            {MonsterDirty::Y, MonsterField::Y, [](const MonsterState& s, uint16_t) { return ToFieldValue(s.y); }},
            {MonsterDirty::Dir, MonsterField::Dir, [](const MonsterState& s, uint16_t) { return ToFieldValue(s.dir); }},
            {0, MonsterField::MaxHp, [](const MonsterState& s, uint16_t) { return ToFieldValue(s.data->maxHp); }},
            {0, MonsterField::Attacked, [](const MonsterState& s, uint16_t) { return ToFieldValue(s.attacked); }},
            {0, MonsterField::Type, [](const MonsterState& s, uint16_t zoneID) { return ToFieldValue(Data::HuntingSpeciesID(zoneID, s.data->id)); }},
        };
    }

    int PacketWriter::WriteCharacterDeltaFields(const std::shared_ptr<IPacket>& packet, const CharacterState& state) {
        const auto bit = state.dirtyBit;
        const int count = std::popcount(bit & CharacterDirty::All);
        if (!CanWriteDelta(packet, count, sizeof(DeltaUpdateField))) return 0;
        int written = 0;
        for (const auto& field : CharacterFields) {
            if ((bit & field.dirty) && WriteDeltaField(packet, state.zoneInternalID, static_cast<uint16_t>(field.id), field.read(state)))
                ++written;
        }
        return written;
    }

    bool PacketWriter::WriteCharacterAdd(const std::shared_ptr<IPacket>& packet, const CharacterState& state) {
        size_t count = 1;
        for (const auto& field : CharacterFields) {
            if (field.read(state) != 0)
                ++count;
        }
        if (!CanWriteDelta(packet, count, sizeof(DeltaUpdateField))) return false;
        WriteDeltaField(packet, state.zoneInternalID, static_cast<uint16_t>(DeltaControlField::Add), uint32_t{0});
        for (const auto& field : CharacterFields) {
            if (const auto value = field.read(state); value != 0)
                WriteDeltaField(packet, state.zoneInternalID, static_cast<uint16_t>(field.id), value);
        }
        return true;
    }

    int PacketWriter::WriteMonsterDeltaFields(const std::shared_ptr<IPacket>& packet, const MonsterState& state) {
        const auto bit = state.dirtyBit;
        const int count = std::popcount(static_cast<uint32_t>(bit & MonsterDirty::All)) + (state.attacked != 0 ? 1 : 0);
        if (!CanWriteDelta(packet, count, sizeof(MonsterDeltaField))) return 0;
        int written = 0;
        for (const auto& field : MonsterFields) {
            if ((bit & field.dirty) && WriteMonsterDeltaField(packet, state.internalID, static_cast<uint16_t>(field.id), field.read(state, 0)))
                ++written;
        }
        if (state.attacked != 0 && WriteMonsterDeltaField(packet, state.internalID, static_cast<uint16_t>(MonsterField::Attacked), state.attacked))
            ++written;
        return written;
    }

    bool PacketWriter::WriteMonsterAdd(const std::shared_ptr<IPacket>& packet, const MonsterState& state, uint16_t zoneID) {
        size_t count = 1;
        for (const auto& field : MonsterFields) {
            if (field.read(state, zoneID) != 0)
                ++count;
        }
        if (!CanWriteDelta(packet, count, sizeof(MonsterDeltaField))) return false;
        WriteMonsterDeltaField(packet, state.internalID, static_cast<uint16_t>(DeltaControlField::Add), uint32_t{0});
        for (const auto& field : MonsterFields) {
            if (const auto value = field.read(state, zoneID); value != 0)
                WriteMonsterDeltaField(packet, state.internalID, static_cast<uint16_t>(field.id), value);
        }
        return true;
    }

    std::shared_ptr<IPacket> PacketWriter::GetDeltaHeader(uint16_t zoneID, uint64_t generation) {
        auto packetPtr = AcquireSharedPacket(PacketPoolType::Normal);
        if (!packetPtr) {
            return nullptr;
        }
        auto* packet = InitializePacketHeader<DeltaSnapshotBody>(*packetPtr, OP::ZONE_DELTA_UPDATE_BROADCAST, FLAG_SIMULATION,
            sizeof(PacketHeader) + offsetof(DeltaSnapshotBody, updates));
        packet->body.count = 0;
        packet->body.zoneID = zoneID;
        packet->body.zoneGeneration = generation;
        return packetPtr;
    }

    std::shared_ptr<IPacket> PacketWriter::GetFullHeader(uint16_t zoneID, uint64_t generation) {
        auto packetPtr = AcquireSharedPacket(PacketPoolType::Normal);
        if (packetPtr == nullptr) {
            return nullptr;
        }
        auto* packet = InitializePacketHeader<FullSnapshotBody>(*packetPtr, OP::ZONE_FULL_STATE_BROADCAST, FLAG_SIMULATION,
            sizeof(PacketHeader) + offsetof(FullSnapshotBody, states));
        packet->body.count = 0;
        packet->body.zoneID = zoneID;
        packet->body.zoneGeneration = generation;
        packet->body.ownershipEpoch = 0;
        packet->body.bootstrapID = 0;
        packet->body.bootstrapEnd = 0;
        return packetPtr;
    }

    std::shared_ptr<IPacket> PacketWriter::GetBootstrapFullHeader(bool monsters, uint16_t zoneID, uint64_t generation, uint64_t ownershipEpoch, uint64_t bootstrapID) {
        auto packetPtr = AcquireSharedPacket(PacketPoolType::Normal);
        if (!packetPtr) return nullptr;
        if (monsters) {
            auto* packet = InitializePacketHeader<MonsterFullSnapshotBody>(*packetPtr, OP::MONSTER_FULL_STATE_BROADCAST, FLAG_SIMULATION,
                sizeof(PacketHeader) + offsetof(MonsterFullSnapshotBody, states));
            auto* body = &packet->body;
            body->count = 0; body->zoneID = zoneID; body->zoneGeneration = generation;
            body->ownershipEpoch = ownershipEpoch; body->bootstrapID = bootstrapID; body->bootstrapEnd = 1;
        } else {
            auto* packet = InitializePacketHeader<FullSnapshotBody>(*packetPtr, OP::ZONE_FULL_STATE_BROADCAST, FLAG_SIMULATION,
                sizeof(PacketHeader) + offsetof(FullSnapshotBody, states));
            auto* body = &packet->body;
            body->count = 0; body->zoneID = zoneID; body->zoneGeneration = generation;
            body->ownershipEpoch = ownershipEpoch; body->bootstrapID = bootstrapID; body->bootstrapEnd = 1;
        }
        return packetPtr;
    }

    bool PacketWriter::WriteFullField(std::shared_ptr<IPacket> packetPtr, const CharacterState& state){
        if (packetPtr->GetLength() + sizeof(FullStateField) > packetPtr->GetCapacity())
            return false;
        auto fields = reinterpret_cast<FullStateField*>(packetPtr->GetBuffer());
        packetPtr->SetLength(packetPtr->GetLength() + sizeof(FullStateField));
        packetPtr->Count();
        auto& slot = fields[packetPtr->GetCount() -1];
        slot.zoneInternalID = state.zoneInternalID;
        slot.profileId = state.profileId;
        slot.profileVersion = state.profileVersion;
        slot.hp = state.hp;
        slot.mp = state.mp;
        slot.maxHp = state.maxHp;
        slot.maxMp = state.maxMp;
        slot.exp = state.exp;
        slot.level = state.level;
        slot.dir = state.dir;
        slot.x = state.x;
        slot.y = state.y;
        return true;
    }

    std::shared_ptr<IPacket> PacketWriter::GetMonsterDeltaHeader(uint16_t zoneID, uint64_t generation) {
        auto packetPtr = AcquireSharedPacket(PacketPoolType::Normal);
        if (!packetPtr) {
            return nullptr;
        }
        auto* packet = InitializePacketHeader<MonsterDeltaSnapshotBody>(*packetPtr, OP::MONSTER_DELTA_UPDATE_BROADCAST, FLAG_SIMULATION,
            sizeof(PacketHeader) + offsetof(MonsterDeltaSnapshotBody, updates));
        packet->body.count = 0;
        packet->body.zoneID = zoneID;
        packet->body.zoneGeneration = generation;
        return packetPtr;
    }

    std::shared_ptr<IPacket> PacketWriter::GetMonsterFullHeader(uint16_t zoneID, uint64_t generation) {
        auto packetPtr = AcquireSharedPacket(PacketPoolType::Normal);
        if (packetPtr == nullptr) {
            return nullptr;
        }
        auto* packet = InitializePacketHeader<MonsterFullSnapshotBody>(*packetPtr, OP::MONSTER_FULL_STATE_BROADCAST, FLAG_SIMULATION,
            sizeof(PacketHeader) + offsetof(MonsterFullSnapshotBody, states));
        packet->body.count = 0;
        packet->body.zoneID = zoneID;
        packet->body.zoneGeneration = generation;
        packet->body.ownershipEpoch = 0;
        packet->body.bootstrapID = 0;
        packet->body.bootstrapEnd = 0;
        return packetPtr;
    }

    bool PacketWriter::WriteMonsterFullField(std::shared_ptr<IPacket> packetPtr, const MonsterState& state, uint16_t zoneID) {
        if (packetPtr->GetLength() + sizeof(MonsterFullField) > packetPtr->GetCapacity())
            return false;
        auto fields = reinterpret_cast<MonsterFullField*>(packetPtr->GetBuffer());
        packetPtr->SetLength(packetPtr->GetLength() + sizeof(MonsterFullField));
        packetPtr->Count();
        auto& slot = fields[packetPtr->GetCount() - 1];
        slot.internalId = state.internalID;
        slot.hp = state.hp;
        slot.maxHp = state.data->maxHp;
        slot.dir = state.dir;
        slot.x = state.x;
        slot.y = state.y;
        slot.attacked = state.attacked;
        slot.monsterId = Data::HuntingSpeciesID(zoneID, state.data->id);
        return true;
    }

    std::shared_ptr<IPacket> PacketWriter::GetActionHeader(uint16_t zoneID, uint64_t generation) {
        auto packetPtr = AcquireSharedPacket(PacketPoolType::Normal);
        if (packetPtr == nullptr) {
            return nullptr;
        }
        auto* packet = InitializePacketHeader<ActionResultBody>(*packetPtr, OP::ACTION_RESULT, FLAG_SIMULATION,
            sizeof(PacketHeader) + offsetof(ActionResultBody, actions));
        packet->body.count = 0;
        packet->body.zoneID = zoneID;
        packet->body.zoneGeneration = generation;
        return packetPtr;
    }

    bool PacketWriter::WriteActionField(std::shared_ptr<IPacket> packetPtr, const ActionResult& state) {
        if (packetPtr->GetLength() + sizeof(ActionResultField) > packetPtr->GetCapacity())
            return false;
        auto fields = reinterpret_cast<ActionResultField*>(packetPtr->GetBuffer());
        packetPtr->SetLength(packetPtr->GetLength() + sizeof(ActionResultField));
        packetPtr->Count();
        auto& action = fields[packetPtr->GetCount() - 1];
        action.casterType = state.casterType;
        if (state.casterType == 0)
            action.casterId = state.zoneInternalId;
        else
            action.casterId = static_cast<uint32_t>(state.monsterId);
        action.dir = state.dir;
        action.x = state.x;
        action.y = state.y;
        action.skillSlot = state.skillSlot;
        action.skillId = state.skilIId;
        action.skillPhase = state.skillPhase;
        action.aimAngle = state.aimAngle;
        return true;
    }

    std::shared_ptr<IPacket> PacketWriter::GetInitialChunk(bool useGiant) {
        auto packetPtr = AcquireSharedPacket(useGiant ? PacketPoolType::Giant : PacketPoolType::Big);
        if (!packetPtr) {
            return nullptr;
        }
        packetPtr->SetLength(0);
        return packetPtr;
    }

    void PacketWriter::AddChunk(std::shared_ptr<IPacket> packetPtr, size_t len, uint16_t count) {
        auto header = reinterpret_cast<PacketHeader*>(packetPtr->GetBuffer());
        header->length += static_cast<uint32_t>(len);
        uint16_t* countPtr = reinterpret_cast<uint16_t*>(packetPtr->GetBuffer() + sizeof(PacketHeader));
        *countPtr += count;

    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteEquipmentResponse(const EquipmentResponseBody& body) {
        return WriteFixedPacket(OP::EQUIPMENT_RES, 0, body);
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteBazaarBuyResponse(const MsgBazaarBuyResBody* body) {
        if (body == nullptr)
            return nullptr;

        return WriteFixedPacket(OP::BAZAAR_BUY_RES, 0, BazaarBuyResponseBody{
            .requestID = body->requestID,
            .listingID = body->listingID,
            .resStatus = body->resStatus,
            .itemID = body->resStatus == 1 ? body->itemID : 0,
            .quantity = body->resStatus == 1 ? body->quantity : 0,
            .diamondSpent = body->resStatus == 1 ? body->diamondSpent : 0
        });
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteBazaarOutboxListResponse(const MsgBazaarOutboxListResBody* body) {
        if (body == nullptr || body->count > MAX_BAZAAR_OUTBOX_LIST)
            return nullptr;
        const uint32_t length = sizeof(PacketStruct<BazaarOutboxListResponseBody>) + sizeof(BazaarOutboxItem) * body->count;
        auto packetPtr = AcquireUniquePacket(PacketPoolType::Big);
        if (!packetPtr || packetPtr->GetCapacity() < length)
            return nullptr;
        auto* st = InitializePacketHeader<BazaarOutboxListResponseBody>(*packetPtr, OP::BAZAAR_OUTBOX_LIST_RES, 0, length);
        st->body = { body->requestID, body->resStatus, body->processingCount, body->count };
        auto* rows = reinterpret_cast<BazaarOutboxItem*>(packetPtr->GetBuffer() + sizeof(*st));
        for (uint16_t i = 0; i < body->count; ++i) {
            const auto& row = body->rows[i];
            rows[i] = { row.eventID, row.listingID, row.itemID, row.quantity };
        }
        return packetPtr;
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteBazaarCheckOutboxResponse(const MsgBazaarCheckOutboxResBody* body) {
        if (body == nullptr)
            return nullptr;

        return WriteFixedPacket(OP::BAZAAR_CHECK_OUTBOX_RES, 0, BazaarCheckOutboxResponseBody{
            .requestID = body->requestID,
            .resStatus = body->resStatus,
            .deliveredCount = body->deliveredCount,
            .duplicatedCount = body->duplicatedCount,
            .blockedCount = body->blockedCount
        });
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteBazaarCancelListingResponse(const MsgBazaarCancelListingResBody* body) {
        if (body == nullptr)
            return nullptr;

        return WriteFixedPacket(OP::BAZAAR_CANCEL_LISTING_RES, 0,
            BazaarCancelListingResponseBody{.requestID = body->requestID, .listingID = body->listingID, .resStatus = body->resStatus});
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteBazaarClaimResponse(const MsgBazaarClaimResBody* body) {
        if (body == nullptr)
            return nullptr;

        return WriteFixedPacket(OP::BAZAAR_CLAIM_RES, 0, BazaarClaimResponseBody{
            .requestID = body->requestID,
            .listingID = body->listingID,
            .resStatus = body->resStatus,
            .diamondClaimed = body->resStatus == 1 ? body->diamondClaimed : 0
        });
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteBazaarMyListResponse(const MsgBazaarMyListResBody* body) {
        if (body == nullptr)
            return nullptr;
        const uint16_t count = body->resStatus == RES_STATUS::SUCCESS ? body->count : 0;
        if (count > MAX_BAZAAR_MY_LIST)
            return nullptr;
        const uint32_t length = sizeof(PacketStruct<BazaarMyListResponseBody>) + count * sizeof(BazaarSearchListing);
        auto packetPtr = AcquireUniquePacket(PacketPoolType::Big);
        if (!packetPtr || packetPtr->GetCapacity() < length)
            return nullptr;
        auto* st = InitializePacketHeader<BazaarMyListResponseBody>(*packetPtr, OP::BAZAAR_MY_LIST_RES, 0, length);
        st->body = { body->requestID, body->resStatus, count };
        auto* rows = reinterpret_cast<BazaarSearchListing*>(packetPtr->GetBuffer() + sizeof(*st));
        for (uint16_t i = 0; i < count; ++i) {
            const auto& row = body->listings[i];
            rows[i] = { row.listingID, row.sellerCharacterID, row.itemID, row.quantity,
                row.price, row.registeredAt, row.status };
        }
        return packetPtr;
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteBazaarSearchResponse(const MsgBazaarSearchResBody* body) {
        if (body == nullptr)
            return nullptr;
        const uint16_t count = body->resStatus == RES_STATUS::SUCCESS ? body->count : 0;
        if (count > MAX_BAZAAR_SEARCH_RESULT)
            return nullptr;
        const uint32_t length = sizeof(PacketStruct<BazaarSearchResponseBody>) + count * sizeof(BazaarSearchListing);
        auto packetPtr = AcquireUniquePacket(PacketPoolType::Big);
        if (!packetPtr || packetPtr->GetCapacity() < length)
            return nullptr;
        auto* st = InitializePacketHeader<BazaarSearchResponseBody>(*packetPtr, OP::BAZAAR_SEARCH_RES, 0, length);
        st->body = { body->requestID, body->resStatus, count };
        auto* rows = reinterpret_cast<BazaarSearchListing*>(packetPtr->GetBuffer() + sizeof(*st));
        for (uint16_t i = 0; i < count; ++i) {
            const auto& row = body->listings[i];
            rows[i] = { row.listingID, row.sellerCharacterID, row.itemID, row.quantity,
                row.price, row.registeredAt, row.status };
        }
        return packetPtr;
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteBazaarRegisterResponse(const MsgBazaarRegisterResBody* body) {
        if (body == nullptr)
            return nullptr;

        return WriteFixedPacket(OP::BAZAAR_REGISTER_RES, 0,
            BazaarRegisterResponseBody{.requestID = body->requestID, .resStatus = body->resStatus});
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteWalletGoldResponse(const MsgCurrencyResBody* body) {
        if (body == nullptr)
            return nullptr;

        return WriteFixedPacket(OP::WALLET_GOLD_RES, 0,
            WalletGoldResponseBody{.requestID = body->requestID, .resStatus = body->resStatus, .gold = body->resStatus == 1 ? body->gold : 0});
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteWalletDiamondResponse(const MsgDiamondResBody* body) {
        if (body == nullptr)
            return nullptr;

        return WriteFixedPacket(OP::WALLET_DIAMOND_RES, 0,
            WalletDiamondResponseBody{.requestID = body->requestID, .resStatus = body->resStatus, .diamond = body->resStatus == 1 ? body->diamond : 0});
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteProfileBatchRes(const ProfileEntry* entries, uint16_t count) {
        auto packetPtr = AcquireUniquePacket(PacketPoolType::Big);
        if (packetPtr == nullptr) {
            return nullptr;
        }
        const size_t fixedLen = sizeof(PacketHeader) + offsetof(ProfileBatchResBody, entries);
        if (count > MAX_PROFILE_BATCH)
            count = MAX_PROFILE_BATCH;
        // 클램프
        while (count > 0 && fixedLen + count * sizeof(ProfileEntry) > packetPtr->GetCapacity())
            count--;

        auto* packet = InitializePacketHeader<ProfileBatchResBody>(*packetPtr, OP::PROFILE_BATCH_RES, 0,
            static_cast<uint32_t>(fixedLen + count * sizeof(ProfileEntry)));
        packet->body.count = count;
        for (uint16_t i = 0; i < count; i++) {
            packet->body.entries[i] = entries[i];
        }
        return packetPtr;
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteZoneChangeFailed() {
        return WriteFixedPacket(OP::ZONE_CHANGE_RESPONSE, FLAG_SIMULATION, ZoneChangeResponseBody{});
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteZoneChangeLobby(uint64_t ownershipEpoch) {
        return WriteFixedPacket(OP::ZONE_CHANGE_RESPONSE, FLAG_SIMULATION, ZoneChangeResponseBody{
            .resStatus = static_cast<uint8_t>(ZoneChangeStatus::Lobby),
            .ownershipEpoch = ownershipEpoch
        });
    }

    std::unique_ptr<IPacket, PacketDeleter> PacketWriter::WriteZoneChangeSucess(const ZoneChangeResult& result) {
        return WriteFixedPacket(OP::ZONE_CHANGE_RESPONSE, FLAG_SIMULATION, ZoneChangeResponseBody{
            .resStatus = static_cast<uint8_t>(ZoneChangeStatus::Field),
            .zoneID = result.zoneID,
            .chatID = result.chatID,
            .zoneInternalID = result.internalID,
            .startX = result.x,
            .startY = result.y,
            .zoneGeneration = result.generation,
            .ownershipEpoch = result.ownershipEpoch
        });
    }

    std::unique_ptr<IPacket, PacketDeleter>  PacketWriter::GetPingPacket(uint64_t rtt,uint64_t nowMs) {
        auto packetPtr = AcquireUniquePacket(PacketPoolType::Normal);
        if (!packetPtr) {
            return nullptr;
        }
        auto* packet = InitializePacketHeader<Ping>(*packetPtr, OP::PING, 0);
        packet->body.serverTimeMs = static_cast<uint64_t>(nowMs);
        packet->body.rtt = rtt;
        return packetPtr;
    }
}

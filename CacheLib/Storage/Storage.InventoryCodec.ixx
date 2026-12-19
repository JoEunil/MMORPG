module;
#include <cstring>
#include <cstddef>
#include <cstdint>

export module Cache.Storage.InventoryCodec;
import <array>;
import <istream>;
import <stdexcept>;
import <vector>;
import Core.Interface.IItemData;
import Core.Packet.Config;
import Cache.Storage.Inventory;
import Core.Cache.Message.Types;

export namespace Cache {
    // DB에 저장된 blob 크기. 오래된 형식부터 현재 형식 순서다.
    inline constexpr size_t LEGACY_ITEM_PREFIX_SIZE = 84;
    inline constexpr size_t LEGACY_RING_INVENTORY_SIZE = 352;
    inline constexpr size_t LEGACY_INVENTORY_SIZE = 360;
    inline constexpr size_t WEAPON_INVENTORY_SIZE = 368;
    inline constexpr size_t EQUIPMENT_INVENTORY_SIZE = 376;
    inline constexpr size_t LEGACY_EMPTY_SEED_SIZE = 2404;
    inline constexpr uint32_t WEAPON_INVENTORY_TAG = 0x31514549; // IEQ1

    inline constexpr uint16_t LEGACY_INVENTORY_WAL_TYPE = 1;
    inline constexpr uint16_t WEAPON_INVENTORY_WAL_TYPE = 2;
    inline constexpr uint16_t EQUIPMENT_INVENTORY_WAL_TYPE = 3;

    static_assert(offsetof(InventoryData, items) == 4 && sizeof(Core::MsgInventoryItem) == 8);
    static_assert(offsetof(InventoryData, recentEventIds) == 88);
    static_assert(offsetof(InventoryData, lastLsn) == 352);
    static_assert(offsetof(InventoryData, equipmentFormatTag) == LEGACY_INVENTORY_SIZE);
    static_assert(offsetof(InventoryData, equippedWeaponItemID) == 364);
    static_assert(offsetof(InventoryData, equippedShieldItemID) == 368);
    static_assert(offsetof(InventoryData, equippedBodyItemID) == 372);
    static_assert(sizeof(InventoryData) == EQUIPMENT_INVENTORY_SIZE);

    inline void ValidateInventoryImage(const InventoryData& data, const Core::IItemData& items) {
        if (data.count > Core::MAX_INVENTORY_ITEMS || data.head >= RING_SIZE || data.tail >= RING_SIZE
            || data.equipmentFormatTag != INVENTORY_EQUIPMENT_TAG)
            throw std::runtime_error("Invalid inventory image header.");

        uint16_t count = 0;
        bool weaponOwned = data.equippedWeaponItemID == 0;
        bool shieldOwned = data.equippedShieldItemID == 0;
        bool bodyOwned = data.equippedBodyItemID == 0;
        for (size_t i = 0; i < Core::MAX_INVENTORY_ITEMS; ++i) {
            const auto& item = data.items[i];
            if (item.itemID == 0) {
                if (item.quantity != 0)
                    throw std::runtime_error("Empty inventory slot has quantity.");
                continue;
            }
            if (item.quantity == 0 || item.slot != i)
                throw std::runtime_error("Invalid inventory item slot.");
            // 제약: 슬롯 번호는 겹치지 않지만, 기존 데이터에는 같은 아이템 ID가 여러 슬롯에 있을 수 있다.
            ++count;
            if (item.itemID == data.equippedWeaponItemID) weaponOwned = true;
            if (item.itemID == data.equippedShieldItemID) shieldOwned = true;
            if (item.itemID == data.equippedBodyItemID) bodyOwned = true;
        }
        if (count != data.count || !weaponOwned || !shieldOwned || !bodyOwned
            || !items.CanEquip(Data::EquipmentSlot::Weapon, data.equippedWeaponItemID)
            || !items.CanEquip(Data::EquipmentSlot::Shield, data.equippedShieldItemID)
            || !items.CanEquip(Data::EquipmentSlot::Body, data.equippedBodyItemID))
            throw std::runtime_error("Invalid inventory count or equipment slots.");
    }

    inline InventoryData DecodeInventory(const std::byte* bytes, size_t size, const Core::IItemData& items) {
        if (bytes == nullptr)
            throw std::runtime_error("Unsupported inventory image size.");

        // 제약: 예전 createCharacter.sql은 0으로 채운 2404바이트 인벤토리를 넣었다. 이 값만 받아들이고, 더 큰 슬롯 형식을 추측하거나 아이템을 잘라내지 않는다.
        if (size == LEGACY_EMPTY_SEED_SIZE) {
            for (size_t i = 0; i < size; ++i)
                if (bytes[i] != std::byte{0})
                    throw std::runtime_error("Non-empty legacy seed inventory is unsupported.");
            return EMPTY_INVENTORY;
        }

        switch (size) {
        case LEGACY_ITEM_PREFIX_SIZE:
        case LEGACY_RING_INVENTORY_SIZE:
        case LEGACY_INVENTORY_SIZE:
        case WEAPON_INVENTORY_SIZE:
        case EQUIPMENT_INVENTORY_SIZE:
            break;
        default:
            throw std::runtime_error("Unsupported inventory image size.");
        }

        // 제약: 저장된 바이트를 bool로 복사하기 전에 0·1인지 확인한다. 다른 값은 bool로 정의되지 않은 동작이다.
        if (size >= LEGACY_RING_INVENTORY_SIZE && std::to_integer<uint8_t>(bytes[offsetof(InventoryData, lastOp)]) > 1)
            throw std::runtime_error("Invalid inventory ring operation.");

        InventoryData data = EMPTY_INVENTORY;
        if (size == WEAPON_INVENTORY_SIZE) {
            uint32_t tag = 0;
            std::memcpy(&tag, bytes + offsetof(InventoryData, equipmentFormatTag), sizeof(tag));
            if (tag != WEAPON_INVENTORY_TAG)
                throw std::runtime_error("Invalid weapon-only inventory tag.");
            // 태그와 방패·갑옷 장착값은 현재 형식의 기본값을 유지한다.
            std::memcpy(&data, bytes, LEGACY_INVENTORY_SIZE);
            std::memcpy(&data.equippedWeaponItemID, bytes + offsetof(InventoryData, equippedWeaponItemID),
                sizeof(data.equippedWeaponItemID));
        } else {
            std::memcpy(&data, bytes, size);
        }
        ValidateInventoryImage(data, items);
        return data;
    }

    inline InventoryData ReadInventory(std::istream& stream, const Core::IItemData& items) {
        std::array<std::byte, LEGACY_EMPTY_SEED_SIZE + 1> bytes{};
        stream.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
        if (stream.bad())
            throw std::runtime_error("Inventory image read failed.");
        return DecodeInventory(bytes.data(), static_cast<size_t>(stream.gcount()), items);
    }

    inline std::vector<std::byte> EncodeInventory(const InventoryData& data, const Core::IItemData& items) {
        ValidateInventoryImage(data, items);
        std::vector<std::byte> bytes(EQUIPMENT_INVENTORY_SIZE);
        std::memcpy(bytes.data(), &data, bytes.size());
        return bytes;
    }

    // 정책: 오프라인 버전 되돌리기 전용 변환이다. 새 형식 WAL 레코드가 남아 있으면 쓰지 않는다.
    inline std::vector<std::byte> EncodeLegacyInventory(const InventoryData& data, const Core::IItemData& items) {
        ValidateInventoryImage(data, items);
        if (data.equippedWeaponItemID != 0 || data.equippedShieldItemID != 0 || data.equippedBodyItemID != 0)
            throw std::runtime_error("Unequip every slot before legacy conversion.");
        std::vector<std::byte> bytes(LEGACY_INVENTORY_SIZE);
        std::memcpy(bytes.data(), &data, bytes.size());
        return bytes;
    }

    inline std::vector<std::byte> EncodeInventoryWal(uint64_t characterID, const InventoryData& data, const Core::IItemData& items) {
        if (characterID == 0)
            throw std::runtime_error("Invalid inventory WAL character.");
        auto image = EncodeInventory(data, items);
        std::vector<std::byte> payload(sizeof(characterID) + image.size());
        std::memcpy(payload.data(), &characterID, sizeof(characterID));
        std::memcpy(payload.data() + sizeof(characterID), image.data(), image.size());
        return payload;
    }

    inline constexpr size_t GetInventoryWalImageSize(uint16_t type) noexcept {
        switch (type) {
        case LEGACY_INVENTORY_WAL_TYPE:
            return LEGACY_INVENTORY_SIZE;
        case WEAPON_INVENTORY_WAL_TYPE:
            return WEAPON_INVENTORY_SIZE;
        case EQUIPMENT_INVENTORY_WAL_TYPE:
            return EQUIPMENT_INVENTORY_SIZE;
        default:
            return 0;
        }
    }

    inline InventoryData DecodeInventoryWal(uint16_t type, const std::byte* payload, size_t size, uint64_t& characterID, const Core::IItemData& items) {
        const size_t imageSize = GetInventoryWalImageSize(type);
        if (payload == nullptr || imageSize == 0 || size != sizeof(characterID) + imageSize)
            throw std::runtime_error("Unsupported inventory WAL format.");
        std::memcpy(&characterID, payload, sizeof(characterID));
        if (characterID == 0)
            throw std::runtime_error("Invalid inventory WAL character.");
        return DecodeInventory(payload + sizeof(characterID), imageSize, items);
    }
}

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
import <stdexcept>;

import Cache.Storage.Inventory;
import Cache.Storage.InventoryCodec;
import Core.Data;
import Core.Data.Item;

namespace TestSupport {
    const Data::GameData& GetGameData();
}

TEST(InventoryCodecTest, PreservesEquippedIDsAndChecksTheirSlotsDuringWalReplay) {
    const auto& items = TestSupport::GetGameData().items;
    constexpr uint32_t weaponID = 3;
    constexpr uint32_t potionID = 1;
    constexpr uint64_t characterID = 17;
    Cache::InventoryData inventory = Cache::EMPTY_INVENTORY;
    inventory.count = 2;
    inventory.items[0] = {.itemID = weaponID, .quantity = 1, .slot = 0};
    inventory.items[1] = {.itemID = potionID, .quantity = 1, .slot = 1};
    inventory.equippedWeaponItemID = weaponID;

    auto record = Cache::EncodeInventoryWal(characterID, inventory, items);
    uint64_t restoredCharacter = 0;
    const auto restored = Cache::DecodeInventoryWal(Cache::EQUIPMENT_INVENTORY_WAL_TYPE, record.data(),
        record.size(), restoredCharacter, items);
    EXPECT_EQ(restoredCharacter, characterID);
    EXPECT_EQ(restored.equippedWeaponItemID, weaponID);
    EXPECT_EQ(restored.items[1].itemID, potionID);

    std::memcpy(record.data() + sizeof(characterID) + offsetof(Cache::InventoryData, equippedWeaponItemID),
        &potionID, sizeof(potionID));
    EXPECT_THROW(Cache::DecodeInventoryWal(Cache::EQUIPMENT_INVENTORY_WAL_TYPE, record.data(),
        record.size(), restoredCharacter, items), std::runtime_error);
}

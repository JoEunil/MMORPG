#include <gtest/gtest.h>

#include <cstdint>

import Cache.Storage.Inventory;
import Core.Packet.Config;

namespace {
    Cache::InventoryData WithItem(uint32_t itemID, uint16_t quantity) {
        Cache::InventoryData inventory = Cache::EMPTY_INVENTORY;
        inventory.count = 1;
        inventory.items[0] = {.itemID = itemID, .quantity = quantity, .slot = 0};
        return inventory;
    }
}

TEST(InventoryChangeTest, StacksOnSameItemAndClearsSlotAtZero) {
    auto inventory = WithItem(1, 2);

    const auto added = Cache::ApplyItemChange(inventory, 1, 3);
    EXPECT_EQ(added.status, Cache::ItemChangeStatus::Applied);
    EXPECT_EQ(added.slot, 0);
    EXPECT_EQ(inventory.items[0].quantity, 5);

    const auto removed = Cache::ApplyItemChange(inventory, 1, -5);
    EXPECT_EQ(removed.status, Cache::ItemChangeStatus::Applied);
    EXPECT_EQ(inventory.items[0].itemID, 0u);
    EXPECT_EQ(inventory.count, 0);
}

TEST(InventoryChangeTest, RejectsWithoutChangingImage) {
    auto inventory = WithItem(3, 1);
    inventory.equippedWeaponItemID = 3;

    EXPECT_EQ(Cache::ApplyItemChange(inventory, 3, -1).status, Cache::ItemChangeStatus::Equipped);
    EXPECT_EQ(Cache::ApplyItemChange(inventory, 2, -1).status, Cache::ItemChangeStatus::NotEnough);
    EXPECT_EQ(Cache::ApplyItemChange(inventory, 3, 65535).status, Cache::ItemChangeStatus::Overflow);
    EXPECT_EQ(inventory.items[0].quantity, 1);
    EXPECT_EQ(inventory.count, 1);

    for (uint16_t slot = 0; slot < Core::MAX_INVENTORY_ITEMS; ++slot)
        inventory.items[slot] = {.itemID = 100u + slot, .quantity = 1, .slot = static_cast<uint8_t>(slot)};
    EXPECT_EQ(Cache::ApplyItemChange(inventory, 9999, 1).status, Cache::ItemChangeStatus::NoSlot);
}

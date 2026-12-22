#include <gtest/gtest.h>

#include <cstdint>
import <functional>;
import <utility>;

import Core.Data;
import Core.Data.Item;
import Core.Interface.IItemData;
import Core.Interface.IInventoryOperations;
import Core.Packet.Types;
import Core.World.Cell;
import Core.World.Character.Equipment.Processor;
import Core.World.Character.Equipment;
import Core.World.Character.State;
import Core.World.Storage.Character;

namespace TestSupport {
    const Data::GameData& GetGameData();
}

namespace {
    class Inventory final : public Core::IInventoryOperations {
    public:
        explicit Inventory(Core::EquipmentOperationStatus status) : status(status) {}

        Core::EquipmentStateResult GetEquipmentState(uint64_t) override { return {status}; }
        Core::EquipmentStateResult EquipItem(uint64_t, uint8_t, uint32_t) override { return {status}; }
        void LoadEquipmentState(uint64_t, std::function<void(Core::EquipmentStateResult)> completed) override {
            completed({status});
        }
        Core::ItemOperationResult ConsumeItem(uint64_t, uint32_t) override {
            return {Core::ItemOperationStatus::StorageFailure};
        }
        void GrantItem(uint64_t, uint32_t, uint16_t, std::function<void(Core::ItemOperationResult)> completed) override {
            completed({Core::ItemOperationStatus::StorageFailure});
        }

    private:
        const Core::EquipmentOperationStatus status;
    };
}

TEST(CharacterEquipmentProcessorTest, UsesOnlyItsOwnInventory) {
    Core::ZoneCells cells{};
    Core::ZoneArea area{};
    Core::ZoneCharacterStorage characters(cells, area);
    Core::CharacterState character{};
    character.sessionID = 1;
    character.characterID = 2;
    character.zoneInternalID = 3;
    ASSERT_TRUE(characters.Register(std::move(character)));

    const auto& items = TestSupport::GetGameData().items;
    Inventory missing(Core::EquipmentOperationStatus::Missing);
    Inventory busy(Core::EquipmentOperationStatus::Busy);
    Core::CharacterEquipmentProcessor first(characters, &missing, items);
    Core::CharacterEquipmentProcessor second(characters, &busy, items);
    Core::CharacterEquipmentProcessor noInventory(characters, nullptr, items);

    const auto firstResult = first.Process(1, 1, 1, false, 0, 0);
    const auto secondResult = second.Process(1, 2, 1, false, 0, 0);
    const auto noInventoryResult = noInventory.Process(1, 3, 1, false, 0, 0);

    ASSERT_TRUE(firstResult);
    ASSERT_TRUE(secondResult);
    ASSERT_TRUE(noInventoryResult);
    EXPECT_EQ(firstResult->status, static_cast<uint8_t>(Core::EquipmentStatus::Missing));
    EXPECT_EQ(secondResult->status, static_cast<uint8_t>(Core::EquipmentStatus::Busy));
    EXPECT_EQ(noInventoryResult->status, static_cast<uint8_t>(Core::EquipmentStatus::StorageFailure));
}

TEST(CharacterEquipmentProcessorTest, ResolvesEquippedIDsAgainstTheItemTable) {
    const auto& items = TestSupport::GetGameData().items;
    constexpr uint32_t weaponID = 3;
    constexpr uint32_t shieldID = 4;
    constexpr uint32_t bodyID = 5;
    const auto weapon = items.FindItem(weaponID);
    ASSERT_TRUE(weapon);
    const auto repeated = items.FindItem(weaponID);
    ASSERT_TRUE(repeated);
    EXPECT_EQ(&weapon->get(), &repeated->get());
    EXPECT_FALSE(items.FindItem(0));
    EXPECT_FALSE(items.CanEquip(Data::EquipmentSlot::Shield, weaponID));

    const Core::Equipment equipment(weaponID, shieldID, bodyID);
    EXPECT_EQ(equipment.EffectiveAttack(10, items), 12u);
    EXPECT_EQ(equipment.DefensePercent(items), 5u);
    EXPECT_EQ(equipment.DamageAfterDefense(100, items), 95u);
}

TEST(ItemTableTest, ProvidesItemRulesThroughInterface) {
    const Core::IItemData& items = TestSupport::GetGameData().items;
    EXPECT_EQ(items.FindItemType(1), Data::ItemType::Potion);
    EXPECT_EQ(items.FindItemType(3), Data::ItemType::WeaponShield);
    EXPECT_EQ(items.FindItemType(4), Data::ItemType::WeaponShield);
    EXPECT_EQ(items.FindItemType(5), Data::ItemType::Armor);
    EXPECT_FALSE(items.FindItemType(0));
    EXPECT_TRUE(items.CanEquip(Data::EquipmentSlot::Weapon, 3));
    EXPECT_TRUE(items.CanEquip(Data::EquipmentSlot::Shield, 0));
    EXPECT_FALSE(items.CanEquip(static_cast<Data::EquipmentSlot>(255), 0));
}

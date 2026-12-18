module;
#include <cstdint>

module Cache.Bazaar.Registration;
import <algorithm>;
import <memory>;
import <utility>;
import :Operation;
import Core.Packet.Config;
import Core.Interface.IItemData;
import Cache.Storage;
import Cache.Storage.Inventory;

namespace Cache {
    namespace {
        struct RegistrationSelection {
            BazaarRegistrationStatus failure;
            uint32_t itemID = 0;
        };

        RegistrationSelection ValidateSelection(
            const BazaarRegistrationRequest& request, const InventoryCacheItem& inventory) {
            if (request.inventorySlot >= Core::MAX_INVENTORY_ITEMS || inventory.status != CACHE_STATUS::AVAILABLE)
                return RegistrationSelection{.failure = BazaarRegistrationStatus::Failed};

            const auto& selected = inventory.data.items[request.inventorySlot];
            if (selected.itemID == 0 || selected.slot != request.inventorySlot || request.quantity == 0 || request.price == 0)
                return RegistrationSelection{.failure = BazaarRegistrationStatus::InvalidRequest};
            if (selected.quantity < request.quantity)
                return RegistrationSelection{.failure = BazaarRegistrationStatus::InventoryRejected};

            // 제약: 아이템 ID로 차감하므로 같은 아이템이 여러 슬롯에 있으면 등록을 거부한다.
            for (uint16_t slot = 0; slot < Core::MAX_INVENTORY_ITEMS; ++slot) {
                if (slot != request.inventorySlot && inventory.data.items[slot].itemID == selected.itemID)
                    return RegistrationSelection{.failure = BazaarRegistrationStatus::InvalidRequest};
            }
            return RegistrationSelection{.failure = BazaarRegistrationStatus::Failed, .itemID = selected.itemID};
        }
    }

    void BazaarRegistration::Register(BazaarRegistrationRequest request, Completion completed) {
        const auto selection = ValidateSelection(request, inventory.Getter(request.characterID));
        if (selection.itemID == 0) {
            completed(selection.failure);
            return;
        }

        const auto itemType = itemTable.FindItemType(selection.itemID);
        // 등록 수수료: 판매가의 10%(소수점 이하 버림), 최소 10 Gold.
        constexpr uint64_t BAZAAR_FEE_MIN = 10;
        constexpr uint64_t BAZAAR_FEE_DIVISOR = 10;
        const uint64_t fee = std::max(BAZAAR_FEE_MIN, request.price / BAZAAR_FEE_DIVISOR);
        const auto operation = std::make_shared<RegistrationOperation>(inventory, currency, worker, request, selection.itemID, itemType, fee, std::move(completed));
        operation->Start();
    }
}

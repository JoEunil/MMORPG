module;


module Cache.Bazaar.Registration;
import <algorithm>;
import <memory>;
import <optional>;
import <utility>;
import <tuple>;
import <functional>;
import Core.Packet.Config;
import Core.Interface.IItemData;
import Cache.Storage;
import Cache.Storage.Inventory;
import Cache.Storage.Currency;
import Cache.DB.IWorker;
import Cache.DB.Config;
import Cache.DB.StatementId;
import Cache.Bazaar.Result;
import Core.Cache.Message.Types;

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

            // Removal uses item ID, so duplicate stacks make slot selection ambiguous.
            for (uint16_t slot = 0; slot < Core::MAX_INVENTORY_ITEMS; ++slot) {
                if (slot != request.inventorySlot && inventory.data.items[slot].itemID == selected.itemID)
                    return RegistrationSelection{.failure = BazaarRegistrationStatus::InvalidRequest};
            }
            return RegistrationSelection{.failure = BazaarRegistrationStatus::Failed, .itemID = selected.itemID};
        }
    }

    class BazaarRegistration::Operation : public std::enable_shared_from_this<Operation> {
        CacheStorageInventory& inventory;
        CacheStorageCurrency& currency;
        IDBWorker<DBConnectionBazaar>& worker;
        const BazaarRegistrationRequest request;
        const uint32_t itemID;
        const std::optional<Data::ItemType> itemType;
        const uint64_t fee;
        const Completion completed;

        std::optional<BazaarRegistrationStatus> DeductCosts() {
            const auto inventoryStatus = std::get<0>(inventory.PartialUpdate(
                request.characterID, itemID, 2, -static_cast<int32_t>(request.quantity)));
            if (inventoryStatus != CACHE_STATUS::AVAILABLE)
                return BazaarRegistrationStatus::InventoryRejected;

            const auto feeStatus = std::get<0>(currency.TryWithdrawCurrency(request.characterID, fee));
            if (feeStatus == CACHE_STATUS::AVAILABLE)
                return std::nullopt;

            // The fee was not withdrawn; restore only the item.
            const auto restored = std::get<0>(inventory.PartialUpdate(request.characterID, itemID, 2, request.quantity));
            return restored == CACHE_STATUS::AVAILABLE
                ? BazaarRegistrationStatus::CurrencyRejected : BazaarRegistrationStatus::Unknown;
        }

        bool RestoreCosts() {
            const auto inventoryStatus = std::get<0>(inventory.PartialUpdate(request.characterID, itemID, 2, request.quantity));
            const auto feeStatus = std::get<0>(currency.DepositCurrency(request.characterID, fee));
            return inventoryStatus == CACHE_STATUS::AVAILABLE && feeStatus == CACHE_STATUS::AVAILABLE;
        }

        void ReportUnknown() const {
            Core::errorLogger->LogError("BazaarRegistrationOperation", "register result or compensation unknown; manual investigation required",
                {{"func", __func__}, {"char_id", request.characterID}, {"item_id", itemID}, {"quantity", request.quantity}, {"fee", fee}});
        }

        void CompleteNotStarted() {
            // No INSERT ran; compensation is permitted.
            const auto status = ResolveBazaarRegister([] { return 0; },
                [this] { return RestoreCosts(); }, [this] { ReportUnknown(); });
            completed(static_cast<BazaarRegistrationStatus>(status));
        }

        void HandleDatabaseFailure(IDBWorker<DBConnectionBazaar>::FailureReason reason) {
            if (reason == IDBWorker<DBConnectionBazaar>::FailureReason::NotStarted) {
                CompleteNotStarted();
                return;
            }
            ReportUnknown();
            completed(BazaarRegistrationStatus::Unknown);
        }

        void InsertListing(DBConnectionBazaar& conn) {
            const auto status = ResolveBazaarRegister([this, &conn] {
                return conn.ExecuteUpdate(StatementId::InsertBazaarListing, itemID, request.characterID,
                    static_cast<uint16_t>(*itemType), request.quantity, request.price);
            }, [this] { return RestoreCosts(); }, [this] { ReportUnknown(); });
            completed(static_cast<BazaarRegistrationStatus>(status));
        }

    public:
        Operation(CacheStorageInventory& items, CacheStorageCurrency& gold,
            IDBWorker<DBConnectionBazaar>& dbWorker, BazaarRegistrationRequest registration,
            uint32_t selectedItemID, std::optional<Data::ItemType> selectedItemType, uint64_t registrationFee,
            Completion completion)
            : inventory(items), currency(gold), worker(dbWorker), request(registration), itemID(selectedItemID),
              itemType(selectedItemType), fee(registrationFee), completed(std::move(completion)) {}

        void Start() {
            try {
                const auto failure = !itemType
                    ? std::optional<BazaarRegistrationStatus>{BazaarRegistrationStatus::InvalidRequest}
                    : DeductCosts();
                if (failure) {
                    if (*failure == BazaarRegistrationStatus::Unknown)
                        ReportUnknown();
                    completed(*failure);
                    return;
                }
                // Both queued callbacks retain the request until DB processing finishes.
                const auto operation = shared_from_this();
                const auto outcome = worker.Enqueue([operation](DBConnectionBazaar* conn) {
                    operation->InsertListing(*conn);
                }, [operation](IDBWorker<DBConnectionBazaar>::FailureReason reason) {
                    operation->HandleDatabaseFailure(reason);
                });
                if (outcome != DBEnqueueResult::Queued)
                    CompleteNotStarted();
            }
            catch (...) {
                // Partial mutation or an uncertain enqueue/response must not be retried.
                ReportUnknown();
                completed(BazaarRegistrationStatus::Unknown);
            }
        }
    };

    void BazaarRegistration::Register(BazaarRegistrationRequest request, Completion completed) {
        const auto selection = ValidateSelection(request, inventory.Getter(request.characterID));
        if (selection.itemID == 0) {
            completed(selection.failure);
            return;
        }

        const auto itemType = itemTable.FindItemType(selection.itemID);
        constexpr uint64_t BAZAAR_FEE_MIN = 10;
        constexpr uint64_t BAZAAR_FEE_RATE = 10;
        const uint64_t fee = std::max(BAZAAR_FEE_MIN, request.price / BAZAAR_FEE_RATE);
        const auto operation = std::make_shared<Operation>(inventory, currency, worker,
            request, selection.itemID, itemType, fee, std::move(completed));
        operation->Start();
    }
}

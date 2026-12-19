module;
#include <cstdint>

export module Cache.Bazaar.Registration:Operation;
import <memory>;
import <optional>;
import <functional>;
import <tuple>;
import <utility>;
import Core.Interface.IItemData;
import Core.LoggerGlobal;
import Cache.Storage;
import Cache.Storage.Inventory;
import Cache.Storage.Currency;
import Cache.DB.IWorker;
import Cache.DB.Config;
import Cache.DB.Connection;
import Cache.DB.StatementId;

export namespace Cache {
    struct BazaarRegistrationRequest {
        uint64_t characterID;
        uint16_t quantity;
        uint64_t price;
        uint8_t inventorySlot;
    };

    enum class BazaarRegistrationStatus : uint8_t {
        Failed = 0,
        Success = 1,
        InventoryRejected = 2,
        CurrencyRejected = 3,
        InvalidRequest = 4,
        Unknown = 5
    };
}

namespace Cache {
    // 정책: 등록 실패가 확정된 경우만 보상을 시도하고, 결과가 불명확하면 보상하지 않는다.
    class RegistrationOperation : public std::enable_shared_from_this<RegistrationOperation> {
        using Completion = std::function<void(BazaarRegistrationStatus)>;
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

            // 수수료는 차감되지 않았으므로 아이템만 복구한다.
            const auto restored = std::get<0>(inventory.PartialUpdate(request.characterID, itemID, 2, request.quantity));
            return restored == CACHE_STATUS::AVAILABLE ? BazaarRegistrationStatus::CurrencyRejected : BazaarRegistrationStatus::Unknown;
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

        void CompleteUnknown() {
            ReportUnknown();
            completed(BazaarRegistrationStatus::Unknown);
        }

        void CompleteFailed() {
            // 제약: 등록 실패가 확정된 경우만 보상하며, 부분 보상 가능성이 있으므로 재시도하지 않는다.
            if (RestoreCosts())
                completed(BazaarRegistrationStatus::Failed);
            else
                CompleteUnknown();
        }

        void HandleDatabaseFailure(IDBWorker<DBConnectionBazaar>::FailureReason reason) {
            if (reason == IDBWorker<DBConnectionBazaar>::FailureReason::NotStarted)
                CompleteFailed();
            else
                CompleteUnknown();
        }

        void InsertListing(DBConnectionBazaar& conn) {
            int affected;
            try {
                affected = conn.ExecuteUpdate(StatementId::InsertBazaarListing, itemID, request.characterID,
                    static_cast<uint16_t>(*itemType), request.quantity, request.price);
            }
            catch (...) {
                // COMMIT 여부를 알 수 없으므로 보상하지 않는다.
                CompleteUnknown();
                return;
            }
            if (affected == 1)
                completed(BazaarRegistrationStatus::Success);
            else if (affected == 0)
                CompleteFailed();
            else
                CompleteUnknown();
        }

    public:
        RegistrationOperation(CacheStorageInventory& items, CacheStorageCurrency& gold,
            IDBWorker<DBConnectionBazaar>& dbWorker, BazaarRegistrationRequest registration,
            uint32_t selectedItemID, std::optional<Data::ItemType> selectedItemType, uint64_t registrationFee,
            Completion completion)
            : inventory(items), currency(gold), worker(dbWorker), request(registration), itemID(selectedItemID),
              itemType(selectedItemType), fee(registrationFee), completed(std::move(completion)) {}

        void Start() {
            const auto failure = !itemType ? std::optional<BazaarRegistrationStatus>{BazaarRegistrationStatus::InvalidRequest} : DeductCosts();
            if (failure) {
                if (*failure == BazaarRegistrationStatus::Unknown)
                    ReportUnknown();
                completed(*failure);
                return;
            }
            // 제약: DB 콜백 처리 완료까지 요청 객체의 수명을 유지한다.
            const auto operation = shared_from_this();
            const auto outcome = worker.Enqueue([operation](DBConnectionBazaar* conn) {
                operation->InsertListing(*conn);
            }, [operation](IDBWorker<DBConnectionBazaar>::FailureReason reason) {
                operation->HandleDatabaseFailure(reason);
            });
            if (outcome != DBEnqueueResult::Queued)
                CompleteFailed();
        }
    };
}

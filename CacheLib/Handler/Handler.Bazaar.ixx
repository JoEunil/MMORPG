module;

#include <cstdint>

export module Cache.Handler.Bazaar;
import Cache.Message.ResponseSender;
import Cache.Storage.Inventory;
import Cache.Bazaar.Registration;
import Cache.DB.Config;
import Cache.DB.Connection;
import Cache.DB.IWorker;
import Core.Cache.Message.Types;
import Core.LoggerGlobal;

export namespace Cache {
    class BazaarHandler {
        CacheResponseSender& responses;
        IDBWorker<DBConnectionBazaar>& dbWorkerBazaar;
        CacheStorageInventory& cache_inventory;
        BazaarRegistration& bazaarRegistration;

        template<typename Response, typename Work>
        void EnqueueQuery(Core::MsgHeader header, const Response& failureBody, const char* queueError, Work work);

    public:
        BazaarHandler(CacheResponseSender& sender, IDBWorker<DBConnectionBazaar>& worker,
            CacheStorageInventory& inventory, BazaarRegistration& registration)
            : responses(sender), dbWorkerBazaar(worker), cache_inventory(inventory), bazaarRegistration(registration) {
        }
        void MyList(uint64_t sessionID, Core::MsgBazaarMyListBody request);
        void Search(uint64_t sessionID, Core::MsgBazaarSearchBody request);
        void Register(uint64_t sessionID, Core::MsgBazaarRegisterBody request);
        void Cancel(uint64_t sessionID, Core::MsgBazaarCancelBody request);
        void Buy(uint64_t sessionID, Core::MsgBazaarBuyBody request);
        void CancelListing(uint64_t sessionID, Core::MsgBazaarCancelListingBody request);
        void Claim(uint64_t sessionID, Core::MsgBazaarClaimBody request);
        void OutboxList(uint64_t sessionID, Core::MsgBazaarOutboxListBody request);
        void CheckOutbox(uint64_t sessionID, Core::MsgBazaarCheckOutboxBody request);
    };
}

export module Cache.Bazaar.Handler;
import Cache.Initializer.Declaration;
import Cache.ResponseSender;
import Cache.Storage.Inventory;
import Cache.Bazaar.Registration;
import Cache.Config;
import Cache.DB.Config;
import Cache.DB.Worker;
export import Core.Cache.MessageTypes;
export import Core.LoggerGlobal;

export namespace Cache {

    class BazaarHandler {
        CacheResponseSender* responses = nullptr;
        DBWorker<DBConnectionBazaar>* dbWorkerBazaar = nullptr;
        CacheStorageInventory* cache_inventory = nullptr;
        BazaarRegistration* bazaarRegistration = nullptr;

        template<typename Response, typename Work>
        void EnqueueQuery(Core::MsgHeader header, const Response& failureBody, const char* queueError, Work work);

        void Initialize(CacheResponseSender* sender, DBWorker<DBConnectionBazaar>* worker,
            CacheStorageInventory* inventory, BazaarRegistration* registration) {
            responses = sender;
            dbWorkerBazaar = worker;
            cache_inventory = inventory;
            bazaarRegistration = registration;
        }
        bool IsReady() const {
            if (!responses || !dbWorkerBazaar || !cache_inventory || !bazaarRegistration) {
                Core::sysLogger->LogError("BazaarHandler", "dependencies not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;
    public:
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

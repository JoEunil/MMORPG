module;

#include <cstdint>

export module Cache.Message.Dispatcher;
import <memory>;
import <optional>;
import <utility>;
import Cache.Initializer;
import Cache.Config;
import Cache.Handler.Bazaar;
import Cache.Handler.Currency;
import Cache.Handler.Diamond;
import Cache.Handler.Inventory;
import Cache.Handler.Character;
import Core.Cache.Message.Types;
import Core.Interface.IMessagePool;
import Core.LoggerGlobal;
import Core.Interface.IMessage;

export namespace Cache {

    class MessageDispatcher {
        using ScopedMessage = Core::ScopedMessage;
        BazaarHandler* bazaar = nullptr;
        CurrencyHandler* currency = nullptr;
        DiamondHandler* diamond = nullptr;
        InventoryHandler* inventory = nullptr;
        CharacterHandler* character = nullptr;

        template <typename T>
        bool CheckMessageLength(const Core::IMessage* msg) {
            return msg->GetLength() == sizeof(Core::MsgStruct<T>);
        }

        template<typename Body>
        std::optional<Body> ReadRequest(ScopedMessage& msg) {
            if (!msg || !CheckMessageLength<Body>(msg.get()))
                return std::nullopt;
            const auto request = *Core::parseMsgBody<Body>(msg->GetBuffer());
            msg.reset();
            return request;
        }

        void Initialize(BazaarHandler* bazaarHandler, CurrencyHandler* currencyHandler,
            DiamondHandler* diamondHandler, InventoryHandler* inventoryHandler, CharacterHandler* characterHandler) {
            bazaar = bazaarHandler;
            currency = currencyHandler;
            diamond = diamondHandler;
            inventory = inventoryHandler;
            character = characterHandler;
        }
        bool IsReady() const {
            if (bazaar == nullptr) {
                Core::sysLogger->LogError("MessageDispatcher", "bazaar handler not initialized", {{"func", __func__}});
                return false;
            }
            if (currency == nullptr) {
                Core::sysLogger->LogError("MessageDispatcher", "currency handler not initialized", {{"func", __func__}});
                return false;
            }
            if (diamond == nullptr) {
                Core::sysLogger->LogError("MessageDispatcher", "diamond handler not initialized", {{"func", __func__}});
                return false;
            }
            if (inventory == nullptr) {
                Core::sysLogger->LogError("MessageDispatcher", "inventory handler not initialized", {{"func", __func__}});
                return false;
            }
            if (character == nullptr) {
                Core::sysLogger->LogError("MessageDispatcher", "character handler not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }

        friend class Initializer;
    public:
        void Process(ScopedMessage msg);
    };
}

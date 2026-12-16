module;

#include <cstdint>

export module Cache.Message.Dispatcher;
import <memory>;
import <optional>;
import <utility>;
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
        BazaarHandler& bazaar;
        CurrencyHandler& currency;
        DiamondHandler& diamond;
        InventoryHandler& inventory;
        CharacterHandler& character;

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

    public:
        MessageDispatcher(BazaarHandler& bazaarHandler, CurrencyHandler& currencyHandler,
            DiamondHandler& diamondHandler, InventoryHandler& inventoryHandler, CharacterHandler& characterHandler)
            : bazaar(bazaarHandler), currency(currencyHandler), diamond(diamondHandler),
              inventory(inventoryHandler), character(characterHandler) {
        }
        void Process(ScopedMessage msg);
    };
}

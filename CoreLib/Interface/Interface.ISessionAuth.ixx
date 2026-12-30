module;

export module Core.Interface.ISessionAuth;
import <string>;
import <thread>;
import <functional>;
import <array>;

export namespace Core {
    struct SessionCallbackData {
        uint64_t userID = 0;
        std::array<uint8_t, 37> sessionToken{};
        uint64_t sessionID = 0;
        std::function<void(uint64_t, uint8_t, uint64_t)> callbackFunc;
    };

    class ISessionAuth
    {
    public:
        virtual ~ISessionAuth() = default;
        virtual void CheckSession(SessionCallbackData* privdata) = 0;
    };
}

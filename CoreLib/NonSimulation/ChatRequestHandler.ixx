module;
#include <cstdint>
#include <memory>

export module Core.NonSimulation.ChatRequestHandler;
import Core.Initializer.Declaration;

export import Core.Interface.IPacketView;
export import Core.LoggerGlobal;
import Core.NonSimulation.ChatThreadPool;
import Core.World.Session.SessionManager;

export namespace Core {
    class ChatRequestHandler {
        SessionManager* sessionManager = nullptr;
        ChatThreadPool* chat = nullptr;

        void Initialize(SessionManager* sessionManagerValue, ChatThreadPool* chatValue) {
            sessionManager = sessionManagerValue;
            chat = chatValue;
        }
        bool IsReady() const {
            if (sessionManager == nullptr) {
                sysLogger->LogError("ChatRequestHandler", "sessionManager not initialized", {{"func", __func__}});
                return false;
            }
            if (chat == nullptr) {
                sysLogger->LogError("ChatRequestHandler", "chat not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;

    public:
        // false requests disconnect through the caller's event dispatcher.
        bool Chat(IPacketView* p);
    };
}

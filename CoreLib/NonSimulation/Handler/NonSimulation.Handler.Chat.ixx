module;
#include <cstdint>

export module Core.NonSimulation.Handler.Chat;
import <memory>;

import Core.Interface.IPacketView;
import Core.Chat;
import Core.World.Session.Manager;

export namespace Core {
    class ChatRequestHandler {
        SessionManager& sessionManager;
        ChatThreadPool& chat;

    public:
        ChatRequestHandler(SessionManager& sessionManager, ChatThreadPool& chat)
            : sessionManager(sessionManager), chat(chat) {}

        // false requests disconnect through the caller's event dispatcher.
        bool Chat(IPacketView* p);
    };
}

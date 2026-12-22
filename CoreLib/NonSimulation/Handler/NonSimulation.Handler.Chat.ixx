module;
#include <cstdint>

export module Core.NonSimulation.Handler.Chat;
import <memory>;

import Core.Interface.IPacketView;
import Core.Chat;
import Core.World.Session.Manager;

export namespace Core {
    class ChatRequestHandler {
    public:
        ChatRequestHandler(SessionManager& sessionManager, ChatThreadPool& chat)
            : sessionManager(sessionManager), chat(chat) {}

        // false를 반환하면 호출한 디스패처가 세션을 끊는다.
        bool Chat(IPacketView* p);

    private:
        SessionManager& sessionManager;
        ChatThreadPool& chat;
    };
}

module;

#include <cstddef>
#include <winsock2.h>
#include <cstdint>

export module Net.Handler;
import Net.Initializer.Declaration;
import Net.SessionManager;
import Net.IAbortSocket;
import Net.IReceiveContext;
import Net.Config;
import Core.LoggerGlobal;

export namespace Net {
    class NetHandler {
        SessionManager* sessionManager = nullptr;
        IAbortSocket* abortSocket = nullptr;
        bool IsReady() const {
            if (sessionManager == nullptr) {
                Core::sysLogger->LogError("NetHandler", "sessionManager not initialized", {{"func", __func__}});
                return false;
            }
            if (abortSocket == nullptr) {
                Core::sysLogger->LogError("NetHandler", "abortSocket not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        void Initialize(SessionManager* s, IAbortSocket* a) {
            sessionManager = s;
            abortSocket = a;
        }

        friend class Initializer;
    public:
        bool OnAccept(SOCKET sock) const {
            return sessionManager->AddSession(sock);
        }
        void OnRecv(IReceiveContext* ctx, uint64_t sessionID, SOCKET sock, std::byte* buf, uint16_t len) const {
            if (ctx == nullptr || !ctx->IsSessionAlive(sessionID))
                return;
            const bool validNetwork = sessionManager->UpdateFlood(sock, sessionID, len);
            const bool validPacket = validNetwork && ctx->CheckGameSession() && ctx->EnqueueRecvQ(sessionID, buf, len);
            if (!validPacket) {
                sessionManager->SetContextInvalid(sock, sessionID);
                Core::sysLogger->LogInfo("NetHandler", "game session died", {{"func", __func__}, {"socket", sock}});
                abortSocket->AbortSocket(sock, sessionID);
                return;
            }

        }
        bool OnDisConnect(SOCKET sock) const {
            return sessionManager->Disconnect(sock);
        }
        bool OnDisConnect(SOCKET sock, uint64_t expectedSessionID) const {
            return sessionManager->Disconnect(sock, expectedSessionID);
        }
    };
}

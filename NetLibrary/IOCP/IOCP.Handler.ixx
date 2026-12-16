module;

#include <cstddef>
#include <winsock2.h>
#include <cstdint>

export module Net.IOCP.Handler;
import <optional>;
import Net.Session;
import Net.IOCP.IAbortSocket;
import Net.ClientContext.IReceiveContext;
import Core.LoggerGlobal;

export namespace Net {
    class NetHandler {
        SessionManager& sessionManager;
        IAbortSocket& abortSocket;

    public:
        NetHandler(SessionManager& s, IAbortSocket& a) : sessionManager(s), abortSocket(a)
        {}
        std::optional<uint64_t> OnAccept(SOCKET sock) const {
            return sessionManager.AddSession(sock);
        }
        void OnRecv(IReceiveContext* ctx, uint64_t sessionID, SOCKET sock, std::byte* buf, uint16_t len) const {
            if (ctx == nullptr || !ctx->IsSessionAlive(sessionID))
                return;
            const bool validNetwork = sessionManager.UpdateFlood(sock, sessionID, len);
            const bool validPacket = validNetwork && ctx->CheckGameSession() && ctx->EnqueueRecvQ(sessionID, buf, len);
            if (!validPacket) {
                sessionManager.SetContextInvalid(sock, sessionID);
                Core::sysLogger->LogInfo("NetHandler", "game session died", {{"func", __func__}, {"socket", sock}});
                abortSocket.AbortSocket(sock, sessionID);
                return;
            }

        }
        bool OnDisconnect(SOCKET sock, uint64_t expectedSessionID) const {
            return sessionManager.Disconnect(sock, expectedSessionID);
        }
    };
}

module;

#include <winsock2.h>
#include <windows.h>
#include <mswsock.h>
#include <cassert>

module Net.Session;
import <mutex>;
import <vector>;
import <utility>;
import <optional>;
import Net.Config;
import Net.ClientContext.Pool;
import Net.ClientContext;
import Net.Session.Socket;
import Net.Session.SocketPool;
import :State;
import Core.LoggerGlobal;

namespace Net {
    std::optional<uint64_t> SessionManager::AddSession(SOCKET sock) {
        if (m_connectionCnt.fetch_add(1, std::memory_order_relaxed) >= MAX_CLIENT_CONNECTION) {
            m_connectionCnt.fetch_sub(1, std::memory_order_relaxed);
            return std::nullopt;
        }
        const uint64_t session = m_sessionGenerator.fetch_add(1, std::memory_order_relaxed);
        {
            auto& shard = m_sessionShard[(sock >> 2) & SESSION_SHARD_MASK];
            auto& reverse = m_reverseShard[session & SESSION_SHARD_MASK];
            std::scoped_lock lock(shard.mutex, reverse.mutex);
            assert(!shard.sessions.contains(sock));
            SessionSocket* socket = socketPool.Acquire();
            if (socket == nullptr) {
                m_connectionCnt.fetch_sub(1, std::memory_order_relaxed);
                return std::nullopt;
            }
            auto ctx = contextPool.Acquire(session);
            if (ctx == nullptr) {
                socketPool.Return(socket);
                m_connectionCnt.fetch_sub(1, std::memory_order_relaxed);
                return std::nullopt;
            }
            socket->Open(sock, session);
            SessionEntry entry{ {}, ctx, socket };
            entry.state.InitializeSession(session);
            shard.sessions.emplace(sock, std::move(entry));
            assert(!reverse.socketMap.contains(session));
            reverse.socketMap.insert_or_assign(session, sock);
        }
        Core::gameLogger->LogInfo("SessionManager", "Session added", {{"func", __func__}, {"sessionID", session}, {"socket", sock}});
        return session;
    }

    bool SessionManager::Disconnect(SOCKET sock, uint64_t expectedSessionID) {
        const uint64_t session = expectedSessionID;
        ClientContext* context = nullptr;
        SessionSocket* socket = nullptr;
        {
            auto& shard = m_sessionShard[(sock >> 2) & SESSION_SHARD_MASK];
            auto& reverse = m_reverseShard[session & SESSION_SHARD_MASK];
            std::scoped_lock lock(shard.mutex, reverse.mutex);
            auto stateIt = shard.sessions.find(sock);
            if (stateIt == shard.sessions.end())
                return false;
            if (stateIt->second.state.GetSessionID() != expectedSessionID)
                return false;

            auto reverseIt = reverse.socketMap.find(session);
            assert(reverseIt != reverse.socketMap.end() && reverseIt->second == sock);
            context = stateIt->second.context;
            socket = stateIt->second.socket;
            context->Disconnect();
            shard.sessions.erase(stateIt);
            reverse.socketMap.erase(reverseIt);
        }
        // 제약: 소켓 슬롯은 닫은 뒤에 돌려주고, 연결 수는 슬롯을 돌려준 뒤에 줄인다. 그래야 새 연결이 빈 슬롯을 못 찾는 일이 없다.
        socket->Close(session);
        socketPool.Return(socket);
        contextPool.Return(context);
        m_connectionCnt.fetch_sub(1, std::memory_order_relaxed);
        Core::gameLogger->LogInfo("SessionManager", "Session disconnected", {{"func", __func__}, {"sessionID", session}, {"socket", sock}});
        return true;
    }

    void SessionManager::PreparePing(int shardID, std::vector<PingStruct>& out) {
        auto& shard = m_sessionShard[shardID & SESSION_SHARD_MASK];
        std::lock_guard lock(shard.mutex);
        out.clear();
        for (auto& [socket, entry] : shard.sessions)
        {
            auto& state = entry.state;
            const bool alive = state.CheckSession();
            out.emplace_back(socket, state.GetSessionID(), state.GetRtt(), alive);
            if (alive)
                state.PingSent();
        }
    }

}

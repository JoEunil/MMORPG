module;

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>
#include <mswsock.h>
#include <sstream>
#include <thread>
#include <utility>
#include <vector>

module Net.PingManager;
import Net.Config;
import Net.SessionManager;
import Core.Interface.IPacket;
import Core.LoggerGlobal;

namespace Net {
    void PingManager::PingFunc() {
        auto tid = std::this_thread::get_id();
        std::stringstream ss;
        ss << tid;
        Core::sysLogger->LogInfo( "PingManager", "Ping thread started", {{"func", __func__}, {"threadID", ss.str()}});
        std::vector<PingStruct> clientList;
        // socket, session, rtt
        
        clientList.reserve(MAX_CLIENT_CONNECTION);
        while (m_running.load(std::memory_order_relaxed)) {
            uint64_t missingPingPackets = 0;
            // 여기서 NetSession 체크하고 Ping 송신
            for (int i = 0; i < SESSION_SHARD_SIZE; i++)
            {
                clientList.clear();
                sessionManager->PreparePing(i, clientList);
                // shard lock 아래에서 이번 ping의 미응답 카운트도 증가한다.

                auto now = clock->GetTimeMS();
                for (PingStruct& st: clientList)
                {
                    if (st.isAlive) {
                        auto p = writer->GetPingPacket(st.rtt, now);
                        if (!p) {
                            ++missingPingPackets;
                            continue;
                        }
                        networkSender->SendDataUnique(st.session, std::move(p));
                    }
                    else {
                        Core::errorLogger->LogInfo("PingManager", "not alive", {{"func", __func__}, {"socket", st.socket}});
                        abortSocket->AbortSocket(st.socket, st.session);
                    }
                }
            }
            if (missingPingPackets != 0)
                Core::errorLogger->LogWarn("PingManager", "ping packet unavailable", {{"func", __func__}, {"count", missingPingPackets}});
            std::this_thread::sleep_for(PING_LOOP_WAIT);
        }
    }

}

module;

#include <cstdint>
#include <winsock2.h>

export module Net.Session.Ping;
import <stop_token>;
import <thread>;
import Net.Session;
import Net.IOCP.IAbortSocket;
import Core.Interface.ICachedClock;
import Core.LoggerGlobal;
import Core.Interface.INetworkSender;
import Core.Interface.IPingPacketWriter;

export namespace Net {
    class PingManager {
        SessionManager& sessionManager;
        IAbortSocket& abortSocket;
        Core::INetworkSender& networkSender;
        Core::ICachedClock& clock;
        Core::IPingPacketWriter& writer;
        std::jthread m_pingThread;

        void PingFunc(std::stop_token stop);

    public:
        PingManager(IAbortSocket& a, SessionManager& s, Core::INetworkSender& sender, Core::ICachedClock& c, Core::IPingPacketWriter& w)
            : sessionManager(s), abortSocket(a), networkSender(sender), clock(c), writer(w) {
        }

        void PingStart() {
            m_pingThread = std::jthread([this](std::stop_token stop) { PingFunc(stop); });
        }

        void StopPing() {
            m_pingThread.request_stop();
            if (m_pingThread.joinable())
                m_pingThread.join();
            Core::sysLogger->LogInfo("PingManager", "Ping thread stopped", {{"func", __func__}});
        }
    };
}

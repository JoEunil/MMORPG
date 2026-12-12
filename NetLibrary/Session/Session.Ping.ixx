module;

#include <cstdint>
#include <winsock2.h>

export module Net.Session.Ping;
import <stop_token>;
import <thread>;
import Net.Initializer;
import Net.Session;
import Net.IOCP.IAbortSocket;
import Core.Interface.ICachedClock;
import Core.LoggerGlobal;
import Core.Interface.INetworkSender;
import Core.Interface.IPingPacketWriter;

export namespace Net {
    class PingManager {
        SessionManager* sessionManager = nullptr;
        IAbortSocket* abortSocket = nullptr;
        Core::INetworkSender* networkSender = nullptr;
        Core::ICachedClock* clock = nullptr;
        Core::IPingPacketWriter* writer = nullptr;
        std::jthread m_pingThread;

        void Initialize(IAbortSocket* a, SessionManager* s, Core::INetworkSender* sender, Core::ICachedClock* c, Core::IPingPacketWriter* w) {
            abortSocket = a;
            sessionManager = s;
            networkSender = sender;
            clock = c;
            writer = w;
        }

        bool IsReady() const {
            if (abortSocket == nullptr) {
                Core::sysLogger->LogError("PingManager", "abortSocket not initialized", {{"func", __func__}});
                return false;
            }
            if (sessionManager == nullptr) {
                Core::sysLogger->LogError("PingManager", "sessionManager not initialized", {{"func", __func__}});
                return false;
            }
            if (networkSender == nullptr) {
                Core::sysLogger->LogError("PingManager", "iocp not initialized", {{"func", __func__}});
                return false;
            }
            if (clock == nullptr) {
                Core::sysLogger->LogError("PingManager", "clock not initialized", {{"func", __func__}});
                return false;
            }
            if (writer == nullptr) {
                Core::sysLogger->LogError("PingManager", "writer not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        void PingFunc(std::stop_token stop);

        void PingStart() {
            m_pingThread = std::jthread([this](std::stop_token stop) { PingFunc(stop); });
        }

        void StopPing() {
            m_pingThread.request_stop();
            if (m_pingThread.joinable())
                m_pingThread.join();
            Core::sysLogger->LogInfo("PingManager", "Ping thread stopped", {{"func", __func__}});
        }

        friend class Initializer;
    public:
    };
}

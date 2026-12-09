module;

#include <atomic>
#include <cstdint>
#include <thread>
#include <winsock2.h>

export module Net.PingManager;
import Net.Initializer.Declaration;
import Net.SessionManager;
import Net.IAbortSocket;
import Core.Interface.ICachedClock;
import Core.LoggerGlobal;
import Core.Interface.INetworkSender;
import Core.Interface.IPingPacketWriter;

export namespace Net {
    class PingManager {
        std::thread m_pingThread;
        std::atomic<bool> m_running = false;

        SessionManager* sessionManager = nullptr;
        IAbortSocket* abortSocket = nullptr;
        Core::INetworkSender* networkSender = nullptr;
        Core::ICachedClock* clock = nullptr;
        Core::IPingPacketWriter* writer = nullptr;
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
        void PingFunc();

        void PingStart() {
            m_running.store(true, std::memory_order_relaxed);
            m_pingThread = std::thread(&PingManager::PingFunc, this);
        }

        void StopPing() {
            m_running.store(false, std::memory_order_relaxed);
            if (m_pingThread.joinable())
                m_pingThread.join();
            Core::sysLogger->LogInfo("PingManager", "Ping thread stopped", {{"func", __func__}});
        }

        friend class Initializer;
    public:
    };
}

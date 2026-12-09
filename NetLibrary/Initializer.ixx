module;

#include <winsock2.h>
#include <memory>

export module Net.Initializer;

import Core.Interface.ILogger;
import Core.Interface.INetworkSender;
import Core.Interface.IPacketPoolManager;
import Core.Interface.ICachedClock;
import Core.Interface.IPingPacketWriter;
import Core.Interface.IPacketDispatcher;

export namespace Net {
    // The components are defined in the implementation unit, so they can import this module to befriend Initializer.
    class Initializer {
        struct Components;
        std::unique_ptr<Components> m;

    public:
        class Winsock {
            int startupError;

        public:
            Winsock() {
                WSADATA data{};
                startupError = ::WSAStartup(MAKEWORD(2, 2), &data);
            }
            ~Winsock() {
                if (startupError == 0)
                    ::WSACleanup();
            }

            Winsock(const Winsock&) = delete;
            Winsock& operator=(const Winsock&) = delete;

            int GetStartupError() const { return startupError; }
        };

        Initializer();
        ~Initializer();

        void Initialize(Core::ICachedClock* clock);
        void StopProducers();
        void FinishShutdown();
        void InjectDependencies(Core::IPacketDispatcher* packetDispatcher, Core::IPingPacketWriter* pingPacketWriter);
        bool Start();
        Core::INetworkSender* GetNetworkSender();
        Core::IPacketPoolManager* GetPacketPoolManager();
        bool CheckReady() const;
        // True for a requested shutdown, false if the network reports a fatal error.
        bool WaitCloseSignal();
    };
}

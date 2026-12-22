module;

#include <winsock2.h>

export module Net.Initializer;
import <memory>;

import Core.Interface.INetworkSender;
import Core.Interface.IPacketPoolManager;
import Core.Interface.ICachedClock;
import Core.Interface.IPingPacketWriter;
import Core.Interface.IPacketDispatcher;
export import :Relay; // :Relay exports no declarations; the relays stay hidden

export namespace Net {
    // 정책: 컴포넌트는 구현 단위의 Components에 모아 감추고 힙에 둔다. main은 공개 API에만 의존하고 main의 스택을 쓰지 않는다.
    class Initializer {
    public:
        class Winsock {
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

        private:
            int startupError;
        };

        explicit Initializer(Core::ICachedClock& clock);
        ~Initializer();

        void StopProducers();
        void FinishShutdown();
        void InjectDependencies(Core::IPacketDispatcher* packetDispatcher, Core::IPingPacketWriter* pingPacketWriter);
        bool Start();
        Core::INetworkSender* GetNetworkSender();
        Core::IPacketPoolManager* GetPacketPoolManager();
        bool CheckReady() const;
        // True for a requested shutdown, false if the network reports a fatal error.
        bool WaitCloseSignal();

    private:
        struct Components;
        std::unique_ptr<Components> m;
    };
}

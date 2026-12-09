module;
#include <atomic>
#include <memory>
#include <thread>
#include <vector>

export module Core.NonSimulation.NonSimulationThreadPool;
import Core.Initializer.Declaration;
export import Base.BlockingBackPressureQueue;

export import Core.NonSimulation.NonSimulationDispatcher;
export import Core.NonSimulation.NonSimulationEvent;
export import Core.World.Interface.ILobbyReturnQueue;
export import Core.NonSimulation.Interface.INonSimulationQueue;
export import Core.Interface.IPacketView;
export import Core.NonSimulation.NonSimulationConfig;
export import Core.LoggerGlobal;

export namespace Core {
    // 게임틱 단위로 처리되지 않는 (zone 상태와 관련 없는) 요청 처리
    class NonSimulationThreadPool final : public INonSimulationQueue, public ILobbyReturnQueue {
        std::vector<std::thread> m_threads;
        Base::BlockingBackPressureQueue<NonSimulationEvent, NON_SIMULATION_EVENT_QUEUE_SIZE, NON_SIMULATION_DEFER_QUEUE_SIZE,true> m_eventQueue;

        std::atomic<bool> m_running = false;
        
        NonSimulationDispatcher* dispatcher = nullptr;
        void Initialize(NonSimulationDispatcher* h) { dispatcher = h; }
        void Start();
        void Stop();
        bool IsReady() {
            if (dispatcher == nullptr) {
                sysLogger->LogError("NonSimulationThreadPool", "dispatcher not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        void WorkFunc();
        friend class Initializer;
    public:
        ~NonSimulationThreadPool() override {
            Stop();
        }
        void EnqueuePacket(std::unique_ptr<IPacketView, PacketViewDeleter> packet) override;
        void EnqueueDisconnect(uint64_t sessionID) override;
        void EnqueueLobbyReturn(const std::shared_ptr<ZoneTransfer>& transfer) override;
    };
}

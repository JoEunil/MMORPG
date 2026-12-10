module;

export module Core.NonSimulation.NonSimulationThreadPool;
import <atomic>;
import <memory>;
import <thread>;
import <vector>;
import Core.Initializer;
import Base.Queue.BlockingBackPressure;

import Core.NonSimulation.NonSimulationDispatcher;
import Core.NonSimulation.NonSimulationEvent;
import Core.NonSimulation.NonSimulationThreadPool.ILobbyReturnQueue;
import Core.NonSimulation.NonSimulationThreadPool.INonSimulationQueue;
import Core.Interface.IPacketView;
import Core.NonSimulation.NonSimulationConfig;
import Core.LoggerGlobal;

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

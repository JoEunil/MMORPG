module;

export module Core.NonSimulation.ThreadPool;
import <atomic>;
import <memory>;
import <thread>;
import <vector>;
import Base.Queue.BlockingBackPressure;

import Core.NonSimulation.Dispatcher;
import Core.NonSimulation.Event;
import Core.NonSimulation.ThreadPool.ILobbyReturnQueue;
import Core.NonSimulation.ThreadPool.INonSimulationQueue;
import Core.Interface.IPacketView;
import Core.NonSimulation.Config;

export namespace Core {
    // Zone 틱과 무관한 요청을 처리하는 스레드 풀
    class NonSimulationThreadPool final : public INonSimulationQueue, public ILobbyReturnQueue {
    public:
        explicit NonSimulationThreadPool(NonSimulationDispatcher& dispatcher) : dispatcher(dispatcher) {}

        void Start();
        void Stop();

        ~NonSimulationThreadPool() override {
            Stop();
        }
        void EnqueuePacket(std::unique_ptr<IPacketView, PacketViewDeleter> packet) override;
        void EnqueueDisconnect(uint64_t sessionID) override;
        void EnqueueLobbyReturn(const std::shared_ptr<ZoneTransfer>& transfer) override;

    private:
        std::vector<std::thread> m_threads;
        Base::BlockingBackPressureQueue<NonSimulationEvent, NON_SIMULATION_EVENT_QUEUE_SIZE, NON_SIMULATION_DEFER_QUEUE_SIZE,true> m_eventQueue;

        std::atomic<bool> m_running = false;
        
        NonSimulationDispatcher& dispatcher;
        void WorkFunc();
    };
}

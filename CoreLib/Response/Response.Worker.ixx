module;
#include <cstdint>

export module Core.Response.Worker;
import <atomic>;
import <memory>;
import <thread>;
import Base.DrainableSemaphore;

import Core.Response.Worker.IServerResponseQueue;
import Core.Interface.INetworkSender;
import Core.World.Runtime.EventRouter.IZoneRequestQueue;
import Core.Interface.IPacket;

export namespace Core {
    class ServerResponseWorker : public IServerResponseQueue {
      public:
        ServerResponseWorker(INetworkSender& sender, IZoneRequestQueue& requests);

        void Start();
        void Stop();

        ~ServerResponseWorker();
        bool Enqueue(uint64_t sessionID, std::unique_ptr<IPacket, PacketDeleter> packet) override;
        bool EnqueueThenClose(uint64_t sessionID, std::unique_ptr<IPacket, PacketDeleter> packet) override;
        bool EnqueueZoneChange(uint64_t sessionID, std::unique_ptr<IPacket, PacketDeleter> packet, uint16_t zoneID, uint64_t ownershipEpoch) override;

      private:
        struct Work;
        // 정책: Work 노드를 그대로 이어 대기열로 쓴다. 용량 제한이 없어서 이미 확정된 응답을 버리지 않는다.
        std::atomic<Work*> m_pending = nullptr; // 생산자가 앞에 쌓는 스택
        Work* m_ready = nullptr;                // 워커만 쓰는, 넣은 순서로 뒤집은 배치
        Base::DrainableSemaphore<true> m_available;
        std::thread m_thread;
        std::atomic<bool> m_running = false;
        std::atomic<uint32_t> m_enqueuing = 0;
        INetworkSender& networkSender;
        IZoneRequestQueue& zoneRequests;

        void ThreadFunc();
        void Process(Work& work);
        bool EnqueueWork(std::unique_ptr<Work> work);
    };
}

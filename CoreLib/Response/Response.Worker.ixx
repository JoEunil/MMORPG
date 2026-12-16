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
        struct Work;
        // Work nodes also form the FIFO backlog, so a committed ACK is not dropped on capacity.
        std::atomic<Work*> m_pending = nullptr;
        Work* m_ready = nullptr; // Consumer-only FIFO batch.
        Base::DrainableSemaphore<true> m_available;
        std::thread m_thread;
        std::atomic<bool> m_running = false;
        std::atomic<uint32_t> m_enqueuing = 0;
        INetworkSender& networkSender;
        IZoneRequestQueue& zoneRequests;

        void ThreadFunc();
        void Process(Work& work);
        bool EnqueueWork(std::unique_ptr<Work> work);

      public:
        ServerResponseWorker(INetworkSender& sender, IZoneRequestQueue& requests);

        void Start();
        void Stop();

        ~ServerResponseWorker();
        bool Enqueue(uint64_t sessionID, std::unique_ptr<IPacket, PacketDeleter> packet) override;
        bool EnqueueThenClose(uint64_t sessionID, std::unique_ptr<IPacket, PacketDeleter> packet) override;
        bool EnqueueZoneChange(uint64_t sessionID, std::unique_ptr<IPacket, PacketDeleter> packet, uint16_t zoneID, uint64_t ownershipEpoch) override;
    };
}

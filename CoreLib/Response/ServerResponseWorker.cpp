module;
#include <cstdint>

module Core.Response.Worker;
import <optional>;
import <memory>;
import <thread>;
import <atomic>;

import Core.Interface.INetworkSender;
import Core.World.Runtime.EventRouter.IZoneRequestQueue;
import Core.LoggerGlobal;
import Core.Interface.IPacket;

namespace Core {
    struct ServerResponseWorker::Work {
        struct BootstrapRequest {
            uint16_t zoneID;
            uint64_t ownershipEpoch;
        };
        uint64_t sessionID;
        std::unique_ptr<IPacket, PacketDeleter> packet;
        std::optional<BootstrapRequest> bootstrap;
        bool closeAfterSend = false;
        Work* next = nullptr;
    };

    ServerResponseWorker::ServerResponseWorker() = default;
    ServerResponseWorker::~ServerResponseWorker() {
        Stop();
    }

    void ServerResponseWorker::Initialize(INetworkSender& sender, IZoneRequestQueue& requests) {
        networkSender = &sender;
        zoneRequests = &requests;
    }

    bool ServerResponseWorker::IsReady() const {
        if (!networkSender) {
            sysLogger->LogError("ServerResponseWorker", "network sender not initialized", {{"func", __func__}});
            return false;
        }
        if (!zoneRequests) {
            sysLogger->LogError("ServerResponseWorker", "zone request queue not initialized", {{"func", __func__}});
            return false;
        }

        return true;
    }

    void ServerResponseWorker::Start() {
        m_running.store(true);
        m_thread = std::thread(&ServerResponseWorker::ThreadFunc, this);
    }

    void ServerResponseWorker::Stop() {
        if (!m_running.exchange(false))
            return;
        // Finish admitted pushes before closing the draining semaphore.
        auto active = m_enqueuing.load();
        while (active != 0) {
            m_enqueuing.wait(active);
            active = m_enqueuing.load();
        }
        m_available.Close();
        if (m_thread.joinable())
            m_thread.join();
    }

    bool ServerResponseWorker::EnqueueWork(std::unique_ptr<Work> work) {
        const auto sessionID = work->sessionID;
        if (!work->packet) {
            errorLogger->LogWarn("ServerResponseWorker", "response packet unavailable", {{"func", __func__}, {"sessionID", sessionID}});
            if (!work->closeAfterSend)
                return false;
        }
        m_enqueuing.fetch_add(1);
        const bool accepted = m_running.load();
        if (accepted) {
            auto* entry = work.release();
            auto* head = m_pending.load(std::memory_order_relaxed);
            do {
                entry->next = head;
            } while (!m_pending.compare_exchange_weak(head, entry, std::memory_order_release, std::memory_order_relaxed));
            m_available.Release();
        }
        if (m_enqueuing.fetch_sub(1) == 1)
            m_enqueuing.notify_all();
        if (!accepted)
            errorLogger->LogWarn("ServerResponseWorker", "response queue closed", {{"func", __func__}, {"sessionID", sessionID}});
        return accepted;
    }

    void ServerResponseWorker::ThreadFunc() {
        sysLogger->LogInfo("ServerResponseWorker", "worker started", {{"func", __func__}});
        while (m_available.Acquire()) {
            if (m_ready == nullptr) {
                auto* entry = m_pending.exchange(nullptr, std::memory_order_acquire);
                // Reverse the published stack once per batch to preserve enqueue order.
                while (entry != nullptr) {
                    auto* next = entry->next;
                    entry->next = m_ready;
                    m_ready = entry;
                    entry = next;
                }
            }
            const std::unique_ptr<Work> work(m_ready);
            m_ready = work->next;
            Process(*work);
        }
        sysLogger->LogInfo("ServerResponseWorker", "worker stopped", {{"func", __func__}});
    }

    void ServerResponseWorker::Process(Work& work) {
        if (work.packet)
            networkSender->SendDataUnique(work.sessionID, std::move(work.packet));
        if (work.closeAfterSend) {
            networkSender->CloseAfterSend(work.sessionID);
            return;
        }
        if (work.bootstrap) {
            // Capture bootstrap on the owning Zone only after the ACK is submitted.
            const auto& request = *work.bootstrap;
            if (!zoneRequests->TryEnqueueBootstrap(ZoneSessionContext{.sessionID = work.sessionID, .zoneID = request.zoneID, .ownershipEpoch = request.ownershipEpoch}, false))
                errorLogger->LogWarn("ServerResponseWorker", "bootstrap request rejected", {{"func", __func__}, {"sessionID", work.sessionID}, {"zoneID", request.zoneID}});
        }
    }

    bool ServerResponseWorker::Enqueue(uint64_t sessionID, std::unique_ptr<IPacket, PacketDeleter> packet) {
        return EnqueueWork(std::make_unique<Work>(Work{.sessionID = sessionID, .packet = std::move(packet), .bootstrap = std::nullopt}));
    }

    bool ServerResponseWorker::EnqueueThenClose(uint64_t sessionID, std::unique_ptr<IPacket, PacketDeleter> packet) {
        return EnqueueWork(std::make_unique<Work>(Work{.sessionID = sessionID, .packet = std::move(packet), .bootstrap = std::nullopt, .closeAfterSend = true}));
    }

    bool ServerResponseWorker::EnqueueZoneChange(uint64_t sessionID, std::unique_ptr<IPacket, PacketDeleter> packet, uint16_t zoneID, uint64_t ownershipEpoch) {
        return EnqueueWork(std::make_unique<Work>(Work{.sessionID = sessionID, .packet = std::move(packet), .bootstrap = Work::BootstrapRequest{.zoneID = zoneID, .ownershipEpoch = ownershipEpoch}}));
    }
}

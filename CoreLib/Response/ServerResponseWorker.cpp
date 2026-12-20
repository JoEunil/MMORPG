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

    ServerResponseWorker::ServerResponseWorker(INetworkSender& sender, IZoneRequestQueue& requests)
        : networkSender(sender), zoneRequests(requests) {}
    ServerResponseWorker::~ServerResponseWorker() {
        Stop();
    }

    void ServerResponseWorker::Start() {
        m_running.store(true);
        m_thread = std::thread(&ServerResponseWorker::ThreadFunc, this);
    }

    void ServerResponseWorker::Stop() {
        if (!m_running.exchange(false))
            return;
        // 이미 진행 중인 EnqueueWork가 끝난 뒤에 세마포어를 닫는다.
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
                // 스택을 배치마다 한 번 뒤집어 넣은 순서대로 처리한다.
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
            networkSender.SendDataUnique(work.sessionID, std::move(work.packet));
        if (work.closeAfterSend) {
            networkSender.CloseAfterSend(work.sessionID);
            return;
        }
        if (work.bootstrap) {
            // Zone 변경 응답을 송신 요청한 뒤에만 그 Zone에 bootstrap을 요청한다.
            const auto& request = *work.bootstrap;
            if (!zoneRequests.TryEnqueueBootstrap(ZoneSessionContext{.sessionID = work.sessionID, .zoneID = request.zoneID, .ownershipEpoch = request.ownershipEpoch}, false))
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

module;
#include <cstddef>
#include <cstdint>

export module Core.PerfCollector;
import <chrono>;
import <atomic>;
import <array>;
import <stop_token>;
import <thread>;
import <new>;
import <sstream>;

import Core.LoggerGlobal;
import Core.World.Config;

export namespace Core {
    struct alignas(std::hardware_destructive_interference_size) ZonePerfData {
        std::atomic<uint64_t> packetProcessed{0};
        std::atomic<uint64_t> tick{0};
        std::atomic<uint64_t> actionFieldCount{0};
        std::atomic<uint64_t> deltaFieldCount{0};
        std::atomic<uint64_t> characterCount{0};
        std::atomic<uint64_t> monsterDeltaFieldCount{0};
        std::atomic<uint64_t> monsterCount{0};
        std::atomic<uint64_t> hitCount{0};
        std::atomic<uint64_t> zoneWorkDropCnt{0};
    };

    class CorePerfCollector {
    public:
        void Start() {
            m_thread = std::jthread([this](std::stop_token stop) { ThreadFunc(stop); });
        }
        void Stop() {
            if (!m_thread.joinable())
                return;
            m_thread.request_stop();
            m_thread.join();
            sysLogger->LogInfo("CorePerfCollector", "Core perf collector thread stopped", {{"func", __func__}});
        }
        void ThreadFunc(std::stop_token stop) {
            auto tid = std::this_thread::get_id();
            std::stringstream ss;
            ss << tid;
            sysLogger->LogInfo("CorePerfCollector", "Core perf collector thread started", {{"func", __func__}, {"threadID", ss.str()}});
            while (!stop.stop_requested())
            {
                Flush();
                std::this_thread::sleep_for(std::chrono::seconds(1));
            }
        }
        void AddPacketProcessCnt(uint16_t zoneID, size_t cnt) {
            if (auto* zone = FindZone(zoneID, __func__)) {
                zone->packetProcessed.fetch_add(cnt, std::memory_order_relaxed);
                zone->tick.fetch_add(1, std::memory_order_relaxed);
            }
        }
        void AddActionFieldCnt(uint16_t zoneID, size_t cnt) {
            if (auto* zone = FindZone(zoneID, __func__))
                zone->actionFieldCount.fetch_add(cnt, std::memory_order_relaxed);
        }
        void AddDeltaFieldCnt(uint16_t zoneID, size_t cnt) {
            if (auto* zone = FindZone(zoneID, __func__))
                zone->deltaFieldCount.fetch_add(cnt, std::memory_order_relaxed);
        }
        void UpdateClientCnt(uint16_t zoneID, size_t cnt) {
            if (auto* zone = FindZone(zoneID, __func__))
                zone->characterCount.store(cnt, std::memory_order_relaxed);
        }
        void AddMonsterDeltaFieldCnt(uint16_t zoneID, size_t cnt) {
            if (auto* zone = FindZone(zoneID, __func__))
                zone->monsterDeltaFieldCount.fetch_add(cnt, std::memory_order_relaxed);
        }
        void UpdateMonsterCnt(uint16_t zoneID, size_t cnt) {
            if (auto* zone = FindZone(zoneID, __func__))
                zone->monsterCount.store(cnt, std::memory_order_relaxed);
        }
        void AddHitCnt(uint16_t zoneID) {
            if (auto* zone = FindZone(zoneID, __func__))
                zone->hitCount.fetch_add(1, std::memory_order_relaxed);
        }
        void AddZoneDropCnt(uint16_t zoneID) {
            if (auto* zone = FindZone(zoneID, __func__))
                zone->zoneWorkDropCnt.fetch_add(1, std::memory_order_relaxed);
        }
        void AddChatSend(size_t cnt) {
            chatSendCnt.fetch_add(cnt, std::memory_order_relaxed);
        }
        void AddBroadcastEnqueueCnt() {
            broadcastEnqueueCnt.fetch_add(1, std::memory_order_relaxed);
        }
        void AddBroadcastPopCnt() {
            broadcastPopCnt.fetch_add(1, std::memory_order_relaxed);
        }
        void AddBroadcastSendCnt(size_t cnt) {
            broadcastSendCnt.fetch_add(cnt, std::memory_order_relaxed);
        }
        void AddBroadcastDropCnt() {
            broadcastDropCnt.fetch_add(1, std::memory_order_relaxed);
        }
        void Flush() {
            auto TchatSendCnt = chatSendCnt.load(std::memory_order_relaxed);
            chatSendCnt.store(0, std::memory_order_relaxed);
            auto TbroadcastEnqueueCnt = broadcastEnqueueCnt.load(std::memory_order_relaxed);
            broadcastEnqueueCnt.store(0, std::memory_order_relaxed);
            auto TbroadcastPopCnt = broadcastPopCnt.load(std::memory_order_relaxed);
            broadcastPopCnt.store(0, std::memory_order_relaxed);
            auto TbroadcastSendCnt = broadcastSendCnt.load(std::memory_order_relaxed);
            broadcastSendCnt.store(0, std::memory_order_relaxed);
            auto TbroadcastDropCnt = broadcastDropCnt.load(std::memory_order_relaxed);
            broadcastDropCnt.store(0, std::memory_order_relaxed);

            perfLogger->LogInfo("CorePerfCollector", "perf log per sec", {{"func", __func__}, {"chatSendCnt", TchatSendCnt},
            {"broadcastEnqueueCnt", TbroadcastEnqueueCnt}, {"broadcastPopCnt", TbroadcastPopCnt},
            {"broadcastSendCnt", TbroadcastSendCnt}, {"broadcastWorkDropCnt", TbroadcastDropCnt}});
            for (int i = 0; i < ZONE_COUNT; i++)
            {
                auto& curr = zones[i];
                perfLogger->LogInfo("CorePerfCollector", "zone thread per sec", {{"func", __func__}, {"zoneID", i+1},
                    {"packetProcessed", curr.packetProcessed.load(std::memory_order_relaxed)},
                    {"tick", curr.tick.load(std::memory_order_relaxed)},
                    {"actionFieldCount", curr.actionFieldCount.load(std::memory_order_relaxed)},
                    {"deltaFieldCount", curr.deltaFieldCount.load(std::memory_order_relaxed)},
                    {"characterCount", curr.characterCount.load(std::memory_order_relaxed)},
                    {"monsterDeltaFieldCount", curr.monsterDeltaFieldCount.load(std::memory_order_relaxed)},
                    {"monsterCount", curr.monsterCount.load(std::memory_order_relaxed)},
                    {"hitCount", curr.hitCount.load(std::memory_order_relaxed)},
                    {"zoneWorkDropCount", curr.zoneWorkDropCnt.load(std::memory_order_relaxed)
                }});
                curr.packetProcessed.store(0, std::memory_order_relaxed);
                curr.tick.store(0, std::memory_order_relaxed);
                curr.actionFieldCount.store(0, std::memory_order_relaxed);
                curr.deltaFieldCount.store(0, std::memory_order_relaxed);
                curr.monsterDeltaFieldCount.store(0, std::memory_order_relaxed);
                curr.hitCount.store(0, std::memory_order_relaxed);
                curr.zoneWorkDropCnt.store(0, std::memory_order_relaxed);
            }
            sysLogger->Flush();
            errorLogger->Flush();
            perfLogger->Flush();
            gameLogger->Flush();
        }

    private:
        std::array<ZonePerfData,ZONE_COUNT> zones;
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> chatSendCnt{0};
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> broadcastEnqueueCnt{0};
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> broadcastPopCnt{0};
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> broadcastSendCnt{0};
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> broadcastDropCnt{0};
        char padding[std::hardware_destructive_interference_size - sizeof(uint64_t)];

        std::jthread m_thread;

        ZonePerfData* FindZone(uint16_t zoneID, const char* func) {
            if (zoneID == 0 || zoneID > ZONE_COUNT) {
                errorLogger->LogError("CorePerfCollector", "zoneID out of bound", {{"func", func}, {"zoneID", zoneID}});
                return nullptr;
            }
            return &zones[zoneID - 1];
        }
    };
}

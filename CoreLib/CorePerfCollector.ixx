module;
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <atomic>
#include <array>
#include <thread>
#include <new>

export module Core.CorePerfCollector;
import Core.Initializer.Declaration;

export import Core.LoggerGlobal;
export import Core.World.WorldConfig;

export namespace Core {
    struct alignas(std::hardware_destructive_interference_size) ZonePerfData {// per sec
        // single thread access
        std::atomic<uint64_t> packetProcessed;
        std::atomic<uint64_t> tick;
        std::atomic<uint64_t> actionFieldCount;
        std::atomic<uint64_t> deltaFieldCount;
        std::atomic<uint64_t> characterCount;
        std::atomic<uint64_t> monsterDeltaFieldCount;
        std::atomic<uint64_t> monsterCount;
        std::atomic<uint64_t> hitCount;
        std::atomic<uint64_t> zoneWorkDropCnt;
    };

    class CorePerfCollector {
        std::array<ZonePerfData,ZONE_COUNT> zones;
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> chatSendCnt;
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> broadcastEnqueuCnt;
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> broadcastPopCnt;
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> broadcastSendCnt;
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> broadcastDropCnt;
        char padding[std::hardware_destructive_interference_size - sizeof(uint64_t)];

        std::thread m_thread;
        std::atomic<bool> m_running;

        void Initialize() {
            chatSendCnt.store(0, std::memory_order_relaxed);
            broadcastEnqueuCnt.store(0, std::memory_order_relaxed);
            broadcastPopCnt.store(0, std::memory_order_relaxed);
            broadcastDropCnt.store(0, std::memory_order_relaxed);
            for (int i = 0; i < ZONE_COUNT; i++)
            {
                zones[i].packetProcessed.store(0, std::memory_order_relaxed);
                zones[i].tick.store(0, std::memory_order_relaxed);
                zones[i].actionFieldCount.store(0, std::memory_order_relaxed);
                zones[i].deltaFieldCount.store(0, std::memory_order_relaxed);
                zones[i].characterCount.store(0, std::memory_order_relaxed);
                zones[i].monsterDeltaFieldCount.store(0, std::memory_order_relaxed);
                zones[i].monsterCount.store(0, std::memory_order_relaxed);
                zones[i].hitCount.store(0, std::memory_order_relaxed);
                zones[i].zoneWorkDropCnt.store(0, std::memory_order_relaxed);
            }
        }
        bool IsReady() {
            return true;
        }
        friend class Initializer;
    public:
        void Start() {
            m_running.store(true, std::memory_order_relaxed);
            m_thread = std::thread(&CorePerfCollector::ThreadFunc, this);
        }
        void Stop() {
            if (!m_running.exchange(false, std::memory_order_relaxed))
                return;
            if (m_thread.joinable())
                m_thread.join();
            sysLogger->LogInfo("CorePerfCollector", "Core perf collector thread stopped", {{"func", __func__}});
        }
        void ThreadFunc() {
            auto tid = std::this_thread::get_id();
            std::stringstream ss;
            ss << tid;
            sysLogger->LogInfo("CorePerfCollector", "Core perf collector thread started", {{"func", __func__}, {"threadID", ss.str()}});
            while (m_running.load(std::memory_order_relaxed))
            {
                Flush();
                std::this_thread::sleep_for(std::chrono::seconds(1));
            }
        }
        void AddPacketProcessCnt(uint16_t zoneID, size_t cnt) {
            if (zoneID-1 >= ZONE_COUNT) {
                errorLogger->LogInfo("CorePerfCollector", "AddPacketProcessCnt zoneID out of bound", {{"func", __func__}, {"zoneID", zoneID}});
                return;
            }
            zones[zoneID-1].packetProcessed.fetch_add(cnt, std::memory_order_relaxed);
            zones[zoneID-1].tick.fetch_add(1, std::memory_order_relaxed);

        }
        void AddActionFieldCnt(uint16_t zoneID, size_t cnt) {
            if (zoneID-1 >= ZONE_COUNT) {
                errorLogger->LogInfo("CorePerfCollector", "AddActionPacketCnt zoneID out of bound", {{"func", __func__}, {"zoneID", zoneID}});
                return;
            }
            zones[zoneID-1].actionFieldCount.fetch_add(cnt, std::memory_order_relaxed);
        }
        void AddDeltaFieldCnt(uint16_t zoneID, size_t cnt) {
            if (zoneID-1 >= ZONE_COUNT) {
                errorLogger->LogInfo("CorePerfCollector", "AddDeltaPacketCnt zoneID out of bound", {{"func", __func__}, {"zoneID", zoneID}});
                return;
            }
            zones[zoneID - 1].deltaFieldCount.fetch_add(cnt, std::memory_order_relaxed);
        }
        void UpdateClientCnt(uint16_t zoneID, size_t cnt) {
            if (zoneID-1 >= ZONE_COUNT) {
                errorLogger->LogInfo("CorePerfCollector", "AddFullPacketCnt zoneID out of bound", {{"func", __func__}, {"zoneID", zoneID}});
                return;
            }
            zones[zoneID - 1].characterCount.store(cnt, std::memory_order_relaxed);
        }
        void AddMonsterDeltaFieldCnt(uint16_t zoneID, size_t cnt) {
            if (zoneID-1 >= ZONE_COUNT) {
                errorLogger->LogInfo("CorePerfCollector", "AddMonsterDeltaPacketCnt zoneID out of bound", {{"func", __func__}, {"zoneID", zoneID}});
                return;
            }
            zones[zoneID - 1].monsterDeltaFieldCount.fetch_add(cnt, std::memory_order_relaxed);
        }
        void UpdateMonsterCnt(uint16_t zoneID, size_t cnt) {
            if (zoneID-1 >= ZONE_COUNT) {
                errorLogger->LogInfo("CorePerfCollector", "AddMonsterFullPacketCnt zoneID out of bound", {{"func", __func__}, {"zoneID", zoneID}});
                return;
            }
            zones[zoneID - 1].monsterCount.store(cnt, std::memory_order_relaxed);
        }
        void AddHitCnt(uint16_t zoneID) {
            if (zoneID-1 >= ZONE_COUNT) {
                errorLogger->LogInfo("CorePerfCollector", "AddHitCnt zoneID out of bound", {{"func", __func__}, {"zoneID", zoneID}});
                return;
            }
            zones[zoneID - 1].hitCount.fetch_add(1, std::memory_order_relaxed);
        }
        void AddZoneDropCnt(uint16_t zoneID) {
            if (zoneID - 1 >= ZONE_COUNT) {
                errorLogger->LogInfo("CorePerfCollector", "AddZoneDropCnt zoneID out of bound", {{"func", __func__}, {"zoneID", zoneID}});
                return;
            }
            zones[zoneID - 1].zoneWorkDropCnt.fetch_add(1, std::memory_order_relaxed);
        }
        void AddChatSend(size_t cnt) {
            chatSendCnt.fetch_add(cnt, std::memory_order_relaxed);
        }
        void AddBroadcastEnqueueCnt() {
            broadcastEnqueuCnt.fetch_add(1, std::memory_order_relaxed);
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
            auto TbroadcastEnqueuCnt = broadcastEnqueuCnt.load(std::memory_order_relaxed);
            broadcastEnqueuCnt.store(0, std::memory_order_relaxed);
            auto TbroadcastPopCnt = broadcastPopCnt.load(std::memory_order_relaxed);
            broadcastPopCnt.store(0, std::memory_order_relaxed);
            auto TbroadcastSendCnt = broadcastSendCnt.load(std::memory_order_relaxed);
            broadcastSendCnt.store(0, std::memory_order_relaxed);
            auto TbroadcastDropCnt = broadcastDropCnt.load(std::memory_order_relaxed);
            broadcastDropCnt.store(0, std::memory_order_relaxed);

            perfLogger->LogInfo("CorePerfCollector", "perf log per sec", {{"func", __func__}, {"chatSendCnt", TchatSendCnt},
            {"broadcastEnqueuCnt", TbroadcastEnqueuCnt}, {"broadcastPopCnt", TbroadcastPopCnt},
            {"broadcastSendCnt", TbroadcastSendCnt}, {"brodcastWorkDropCnt", TbroadcastDropCnt}});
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
    };
}

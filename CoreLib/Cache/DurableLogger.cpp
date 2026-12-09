module;
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <memory>
#include <stop_token>
#include <thread>

module Core.Cache.DurableLogger;

import Core.LoggerGlobal;
import Base.WAL;

namespace Core {
    namespace {
        constexpr auto FLUSH_INTERVAL = std::chrono::milliseconds(20);
    }

    struct DurableLogger::State {
        Base::WAL wal;
        bool flushFailed = false;
        std::jthread flushWorker;

        explicit State(const std::string& fileName)
            : wal(fileName, SEGMENT_SIZE, [](const Base::WALHeader&, const std::byte*) {}) {
            if (wal.ReplayDegraded()) {
                errorLogger->LogError("DurableLogger", "closed durable log segment corrupted - quarantined, resuming on a fresh segment", {{"func", __func__}});
            }
            flushWorker = std::jthread([this](std::stop_token stop) {
                while (!stop.stop_requested()) {
                    std::this_thread::sleep_for(FLUSH_INTERVAL);
                    if (!stop.stop_requested())
                        Flush();
                }
                // 멤버 순서상 워커가 WAL보다 먼저 끝나므로 마지막 flush를 해도 된다.
                Flush();
            });
        }

        void Flush() {
            const bool failed = !wal.Fsync();
            if (failed && !flushFailed)
                errorLogger->LogError("DurableLogger", "WAL fsync failed", {{"func", __func__}});
            flushFailed = failed;
        }
    };

    DurableLogger::DurableLogger() = default;
    DurableLogger::~DurableLogger() = default;

    bool DurableLogger::Initialize(const std::string& fileName) noexcept {
        // 다시 초기화할 때는 같은 세그먼트를 열기 전에 이전 워커를 멈춘다.
        m_state.reset();
        try {
            m_state = std::make_unique<State>(fileName);
            return true;
        }
        catch (const std::exception& e) {
            errorLogger->LogError("DurableLogger", "initialization failed", {{"func", __func__}, {"error", e.what()}});
        }
        catch (...) {
            errorLogger->LogError("DurableLogger", "initialization failed", {{"func", __func__}, {"error", "unknown exception"}});
        }
        return false;
    }

    bool DurableLogger::Write(DurableLogType type, const std::byte* payload, size_t length) noexcept {
        if (!m_state) {
            errorLogger->LogError("DurableLogger", "write requested before initialization", {{"func", __func__}, {"type", static_cast<uint16_t>(type)}});
            return false;
        }
        if (payload == nullptr || length == 0) {
            errorLogger->LogError("DurableLogger", "invalid payload", {{"func", __func__}, {"type", static_cast<uint16_t>(type)}, {"length", length}});
            return false;
        }

        try {
            const auto lsn = m_state->wal.Write(payload, length, static_cast<uint16_t>(type));
            if (lsn == 0) {
                errorLogger->LogError("DurableLogger", "WAL append failed", {{"func", __func__}, {"type", static_cast<uint16_t>(type)}, {"length", length}});
                return false;
            }
            return true;
        }
        catch (const std::exception& e) {
            errorLogger->LogError("DurableLogger", "write failed", {{"func", __func__}, {"type", static_cast<uint16_t>(type)}, {"error", e.what()}});
        }
        catch (...) {
            errorLogger->LogError("DurableLogger", "write failed", {{"func", __func__}, {"type", static_cast<uint16_t>(type)}, {"error", "unknown exception"}});
        }
        return false;
    }
}

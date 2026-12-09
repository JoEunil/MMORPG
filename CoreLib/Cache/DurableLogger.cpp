module;
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <memory>

module Core.Cache.DurableLogger;

import Core.LoggerGlobal;
import Base.WAL;

namespace Core {
    DurableLogger::DurableLogger() = default;
    DurableLogger::~DurableLogger() = default;

    bool DurableLogger::Initialize(const std::string& fileName) noexcept {
        try {
            m_wal = std::make_unique<Base::WAL>(fileName, SEGMENT_SIZE, [](const Base::WALHeader&, const std::byte*) {});
            if (m_wal->ReplayDegraded()) {
                errorLogger->LogError("DurableLogger", "closed durable log segment corrupted - quarantined, resuming on a fresh segment", {{"func", __func__}});
            }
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
        if (!m_wal) {
            errorLogger->LogError("DurableLogger", "write requested before initialization", {{"func", __func__}, {"type", static_cast<uint16_t>(type)}});
            return false;
        }
        if (payload == nullptr || length == 0) {
            errorLogger->LogError("DurableLogger", "invalid payload", {{"func", __func__}, {"type", static_cast<uint16_t>(type)}, {"length", length}});
            return false;
        }

        try {
            const auto lsn = m_wal->Write(payload, length, static_cast<uint16_t>(type));
            if (lsn == 0) {
                errorLogger->LogError("DurableLogger", "WAL append failed", {{"func", __func__}, {"type", static_cast<uint16_t>(type)}, {"length", length}});
                return false;
            }
            if (!m_wal->Fsync()) {
                errorLogger->LogError("DurableLogger", "WAL fsync failed", {{"func", __func__}, {"type", static_cast<uint16_t>(type)}, {"lsn", lsn}});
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

module;
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

export module Core.Cache.DurableLogger;

export import Core.Interface.IDurableLog;

// BaseLib is still header-based; keep the forward declaration attached to the global module.
extern "C++" {
    namespace Base {
        class WAL;
    }
}

export namespace Core {
    class DurableLogger : public IDurableLog {
        static constexpr uint32_t SEGMENT_SIZE = 1000000;

        std::unique_ptr<Base::WAL> m_wal;

    public:
        DurableLogger();
        ~DurableLogger() override;

        DurableLogger(const DurableLogger&) = delete;
        DurableLogger& operator=(const DurableLogger&) = delete;

        bool Initialize(const std::string& fileName = "backpressure") noexcept;
        bool Write(DurableLogType type, const std::byte* payload, size_t length) noexcept override;
    };
}

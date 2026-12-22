module;
#include <cstddef>
#include <cstdint>

export module Core.Cache.DurableLogger;
import <memory>;
import <string>;

import Core.Interface.IDurableLog;

export namespace Core {
    class DurableLogger : public IDurableLog {
    public:
        DurableLogger();
        ~DurableLogger() override;

        DurableLogger(const DurableLogger&) = delete;
        DurableLogger& operator=(const DurableLogger&) = delete;

        bool Initialize(const std::string& fileName = "backpressure") noexcept;
        bool Write(DurableLogType type, const std::byte* payload, size_t length) noexcept override;

    private:
        static constexpr uint32_t SEGMENT_SIZE = 1000000;

        struct State;
        std::unique_ptr<State> m_state;
    };
}

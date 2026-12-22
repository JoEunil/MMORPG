module;
#include <spdlog/spdlog.h>
#include <spdlog/async.h>
#include <spdlog/sinks/basic_file_sink.h>

export module External.Logger;
import <string>;
import <memory>;
import <atomic>;
import <thread>;
import <stdexcept>;
import <utility>;
import External.Config;
import Core.Interface.ILogger;
import Core.Interface.ILogFormatter;
import Core.Interface.LogRecord;

export namespace External {
    // 정책: 모든 로거가 하나의 비동기 큐를 공유하며, 큐가 가득 차면 호출 스레드가 대기한다.
    //       소멸 시 flush를 요청하고, main은 모든 로거가 소멸한 뒤 공유 스레드풀을 종료한다.
    class Logger : public Core::ILogger
    {
    public:
        explicit Logger(std::shared_ptr<const Core::ILogFormatter> formatter)
            : m_formatter(std::move(formatter)) {
            if (!m_formatter)
                throw std::invalid_argument("Logger requires a formatter");
        }

        static void Initialize() {
            spdlog::init_thread_pool(LOG_Q_SIZE, LOG_THREAD_SIZE);
        }
        ~Logger() {
            if (m_running.load(std::memory_order_relaxed) && m_logger) {
                m_logger->flush();
                m_running.store(false, std::memory_order_relaxed);
            }
        }
        void CreateSink(const std::string& logFileName);

        void LogInfo(const std::string& msg) override {
            if (m_running.load(std::memory_order_relaxed)) {
                m_logger->info(msg);
            }
        }

        void LogError(const std::string& msg) override {
            if (m_running.load(std::memory_order_relaxed)) {
                m_logger->error(msg);
            }
        }

        void LogWarn(const std::string& msg) override {
            if (m_running.load(std::memory_order_relaxed)) {
                m_logger->warn(msg);
            }
        }
        void LogInfo(const std::string& event, const std::string& msg, std::initializer_list<Core::LogField> fields = {}) override {
            WriteStructured(Core::LogRecord{
                .level = Core::LogLevel::Info,
                .event = event,
                .message = msg,
                .fields = {fields.begin(), fields.size()}
            });
        }
        void LogError(const std::string& event, const std::string& msg, std::initializer_list<Core::LogField> fields = {}) override {
            WriteStructured(Core::LogRecord{
                .level = Core::LogLevel::Error,
                .event = event,
                .message = msg,
                .fields = {fields.begin(), fields.size()}
            });
        }
        void LogWarn(const std::string& event, const std::string& msg, std::initializer_list<Core::LogField> fields = {}) override {
            WriteStructured(Core::LogRecord{
                .level = Core::LogLevel::Warning,
                .event = event,
                .message = msg,
                .fields = {fields.begin(), fields.size()}
            });
        }
        void Flush() override {
            if (m_running.load(std::memory_order_relaxed))  {
                m_logger->flush();
            }
        }

    private:
        std::shared_ptr<spdlog::logger> m_logger;
        std::atomic<bool> m_running = false;
        std::shared_ptr<const Core::ILogFormatter> m_formatter;

        void WriteStructured(const Core::LogRecord& record) {
            // 제약: 큐에 넘기기 전에 LogRecord가 빌린 문자열과 필드를 포맷한다.
            const auto message = m_formatter->Format(record);
            switch (record.level) {
            case Core::LogLevel::Info: LogInfo(message); break;
            case Core::LogLevel::Warning: LogWarn(message); break;
            case Core::LogLevel::Error: LogError(message); break;
            }
        }
    };
}

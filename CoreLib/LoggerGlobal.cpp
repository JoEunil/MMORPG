module;

#include <string>
#include <memory>

module Core.LoggerGlobal;
import Core.Interface.LogRecord;

namespace Core {
    class NullLogger : public ILogger {
    public:
        void CreateSink(const std::string&) override {}
        void LogInfo(const std::string&) override {}
        void LogError(const std::string&) override {}
        void LogWarn(const std::string&) override {}
        void LogInfo(const std::string&, const std::string&, std::initializer_list<LogField>) override {}
        void LogError(const std::string&, const std::string&, std::initializer_list<LogField>) override {}
        void LogWarn(const std::string&, const std::string&, std::initializer_list<LogField>) override {}
        void Flush() override {}
    };
    std::unique_ptr<ILogger> sysLogger = std::make_unique<NullLogger>();
    std::unique_ptr<ILogger> gameLogger = std::make_unique<NullLogger>();
    std::unique_ptr<ILogger> errorLogger = std::make_unique<NullLogger>();
    std::unique_ptr<ILogger> perfLogger = std::make_unique<NullLogger>();
}

module;
#include <memory>

export module Core.LoggerGlobal;

export import Core.Interface.ILogger;

export namespace Core {
    extern std::unique_ptr<ILogger> sysLogger;
    extern std::unique_ptr<ILogger> gameLogger;
    extern std::unique_ptr<ILogger> errorLogger;
    extern std::unique_ptr<ILogger> perfLogger;
}

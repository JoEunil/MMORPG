module;

export module Core.Interface.ILogFormatter;
import <string>;

import Core.Interface.LogRecord;

export namespace Core {
    class ILogFormatter {
    public:
        virtual ~ILogFormatter() = default;
        virtual std::string Format(const LogRecord& record) const = 0;
    };
}

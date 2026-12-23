module;
#include <nlohmann/json.hpp>

export module External.Logger.JsonFormatter;
import <chrono>;
import <functional>;
import <thread>;
import <variant>;
import Core.Interface.ILogFormatter;
import Core.Interface.LogRecord;

export namespace External {
    struct JsonLogValue {
        template<typename T>
        nlohmann::json operator()(const T& value) const { 
            return nlohmann::json(value); 
        }
    };

    class JsonUtility final : public Core::ILogFormatter {
    public:
        std::string Format(const Core::LogRecord& record) const override {
            nlohmann::json data;
            for (const auto& field : record.fields)
                data[field.key] = std::visit(JsonLogValue{}, field.value);
            size_t thread_id = std::hash<std::thread::id>{}(std::this_thread::get_id());
            auto ts = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()
            ).count();
            // 정책: 예외 메시지는 UTF-8이 아닐 수 있다. catch 안의 로그가 다시 예외를 던지지 않도록 잘못된 바이트를 대체 문자로 바꾼다.
            return nlohmann::json{
                {"timestamp", ts},
                {"event", std::string(record.event)},
                {"thread_id", thread_id},
                {"msg", std::string(record.message)},
                {"data", data}
            }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        }
    };
}

module;

#include <spdlog/spdlog.h>
#include <spdlog/async.h>
#include <spdlog/sinks/basic_file_sink.h>

module External.Logger;
import <filesystem>;
import <fstream>;
import <string>;
import <memory>;
import <atomic>;
import <thread>;
import <stdexcept>;
import <utility>;

namespace External {
    void Logger::CreateSink(const std::string& logFileName) {
        if (m_running.load(std::memory_order_relaxed)) {
            return; 
        }
        std::string filePath = "logs/" + logFileName + ".log";
        std::error_code dirError;
        std::filesystem::create_directories("logs", dirError); 
        std::ofstream out(filePath, std::ios::out | std::ios::binary);
        const char* bom = "\xEF\xBB\xBF";
        out.write(bom, 3);
        out.close();
        // BOM은 텍스트 파일 맨 앞의 바이트 시퀀스, 인코딩을 나타내기 위함
        // 메모장에서 자동으로 인식
        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(filePath, false);
        m_logger = std::make_shared<spdlog::async_logger>(
            logFileName,
            spdlog::sinks_init_list{ sink },
            spdlog::thread_pool(),
            spdlog::async_overflow_policy::block
        );
        m_logger->set_level(spdlog::level::info);
        // 출력할 로그의 최소 레벨 기준
        m_logger->flush_on(spdlog::level::err);
        m_logger->set_pattern("%v");  // 포맷 없이 메시지만 출력
        // flush 할 로그의 레벨
        spdlog::register_logger(m_logger);
        m_running.store(true, std::memory_order_relaxed);
    }
}

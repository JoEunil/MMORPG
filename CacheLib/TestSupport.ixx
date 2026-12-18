module;
#include <cstddef>
#include <cstdlib>
#include <cstdio>

export module Cache.TestSupport;
import <string>;

export namespace Cache {
    inline std::string GetEnvVar(const char* name) {
        char* buf = nullptr;
        size_t len = 0;
        if (_dupenv_s(&buf, &len, name) != 0 || buf == nullptr)
            return {};
        std::string value(buf);
        std::free(buf);
        return value;
    }

#ifdef _DEBUG
    // 장애 복구 테스트에서 지정된 지점에 도달하면 프로세스를 강제 종료한다.
    inline void CrashPointForTest(const char* name) {
        static const std::string target = GetEnvVar("CRASH_POINT");
        if (!target.empty() && target == name) {
            std::printf("[CRASH_POINT] %s - abort\n", name);
            std::fflush(stdout);
            std::abort();
        }
    }
#else
    inline void CrashPointForTest(const char*) {}
#endif
}

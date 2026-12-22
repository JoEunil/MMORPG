module;
#include <cstdint>
#include <hiredis/include/async.h>

#include <event2/event.h>

export module External.SessionAuth;
import <thread>;
import <memory>;
import <mutex>;
import <vector>;
import Core.Interface.ISessionAuth;

export namespace External {
    // 정책: 서버 종료 시 남은 인증 요청을 응답 없이 폐기한다.
    // 동기화: 요청 큐와 종료 상태의 스레드 간 접근은 m_mutex로 보호한다.
    //           실행 중 Redis 컨텍스트는 이벤트 루프 스레드에서만 접근한다.
    class SessionAuth : public Core::ISessionAuth {
    public:
        SessionAuth(const char* host, uint16_t port);
        ~SessionAuth() { Stop(); }
        void Stop();
        void CheckSession(Core::SessionCallbackData* privdata) override;

    private:
        redisAsyncContext* m_context = nullptr;
        struct event_base* m_eventBase = nullptr;
        struct event* m_commandEvent = nullptr;
        std::thread m_thread;
        std::mutex m_mutex;
        std::vector<std::unique_ptr<Core::SessionCallbackData>> m_pending;
        bool m_stopping = false;
        void ProcessRequests();
        void DiscardEvents();
    };
}

module;

#include <cstring>

#include <hiredis/include/hiredis.h>
#include <hiredis/include/adapters/libevent.h>

#include <event2/event.h>
#include <event2/thread.h>
#include <cstdint>

module External.SessionAuth;
import <stdexcept>;
import <utility>;
import <thread>;
import <memory>;
import <mutex>;
import <vector>;
import Core.LoggerGlobal;

namespace External {
    namespace {
        void Complete(std::unique_ptr<Core::SessionCallbackData> data, uint8_t result) {
            data->callbackFunc(data->sessionID, result, data->userID);
        }

        void RedisCallback(redisAsyncContext* context, void* response, void* privdata) {
            std::unique_ptr<Core::SessionCallbackData> data(static_cast<Core::SessionCallbackData*>(privdata));
            // 제약: redisAsyncFree가 호출한 콜백은 요청 데이터만 해제한다.
            if (context->c.flags & REDIS_FREEING)
                return;

            const auto* reply = static_cast<redisReply*>(response);
            // 제약: Redis에는 UUID 36바이트를 저장하고, 패킷 토큰은 끝에 널 문자를 붙인다.
            const size_t tokenLength = data->sessionToken.size() - 1;
            const bool matches = reply && reply->type == REDIS_REPLY_STRING && reply->str
                && reply->len == tokenLength && data->sessionToken.back() == 0
                && std::memcmp(reply->str, data->sessionToken.data(), tokenLength) == 0;
            Complete(std::move(data), matches ? 1 : 0);
        }
    }

    // 제약: 이벤트 루프를 생성하기 전에 libevent의 스레드 지원을 설정한다.
    SessionAuth::SessionAuth(const char* host, uint16_t port) {
        if (evthread_use_windows_threads() != 0)
            throw std::runtime_error("Failed to initialize libevent threading");
        try {
            m_eventBase = event_base_new();
            if (!m_eventBase)
                throw std::runtime_error("Failed to create authentication event loop");
            m_commandEvent = event_new(m_eventBase, -1, EV_PERSIST,
                [](evutil_socket_t, short, void* self) {
                    static_cast<SessionAuth*>(self)->ProcessRequests();
                }, this);
            if (!m_commandEvent)
                throw std::runtime_error("Failed to create authentication command event");

            m_context = redisAsyncConnect(host, port);
            if (!m_context || m_context->err)
                throw std::runtime_error("Redis authentication connection failed");
            m_context->data = this;
            if (redisLibeventAttach(m_context, m_eventBase) != REDIS_OK)
                throw std::runtime_error("Failed to attach Redis authentication connection");
            if (redisAsyncSetConnectCallback(m_context, [](const redisAsyncContext* c, int status) {
                if (status != REDIS_OK) {
                    static_cast<SessionAuth*>(c->data)->m_context = nullptr;
                    if (Core::sysLogger)
                        Core::sysLogger->LogError("SessionAuth", "Redis(session) connect failed", {{"func", __func__}});
                }
            }) != REDIS_OK || redisAsyncSetDisconnectCallback(m_context, [](const redisAsyncContext* c, int) {
                static_cast<SessionAuth*>(c->data)->m_context = nullptr;
            }) != REDIS_OK)
                throw std::runtime_error("Failed to register Redis authentication callbacks");

            m_thread = std::thread([this] {
                // 제약: Redis 연결이 끊긴 뒤 들어오는 요청에도 실패를 응답할 수 있도록 루프를 유지한다.
                event_base_loop(m_eventBase, EVLOOP_NO_EXIT_ON_EMPTY);
            });
        }
        catch (...) {
            Stop();
            throw;
        }
    }

    // 동기화: 요청을 꺼낸 뒤 Redis 제출과 결과 콜백은 락 밖에서 실행한다.
    void SessionAuth::ProcessRequests() {
        std::vector<std::unique_ptr<Core::SessionCallbackData>> pending;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_stopping) {
                event_base_loopbreak(m_eventBase);
                return;
            }
            pending.swap(m_pending);
        }
        for (auto& data : pending) {
            if (m_context && redisAsyncCommand(m_context, RedisCallback, data.get(),
                "GET %llu", static_cast<unsigned long long>(data->userID)) == REDIS_OK) {
                // 제약: 등록된 요청 데이터는 Redis 콜백에서 회수한다.
                data.release();
            }
            else {
                Complete(std::move(data), 0);
            }
        }
    }

    // 동기화: 요청 등록과 루프 알림을 같은 락에서 처리해 종료 중 이벤트 해제와 겹치지 않게 한다.
    void SessionAuth::CheckSession(Core::SessionCallbackData* privdata) {
        std::unique_ptr<Core::SessionCallbackData> data(privdata);
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_stopping)
            return;
        m_pending.push_back(std::move(data));
        event_active(m_commandEvent, 0, 0);
    }

    // 제약: 새 요청을 차단하고 루프 스레드가 끝난 뒤 Redis와 이벤트 자원을 해제한다.
    void SessionAuth::Stop() {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stopping = true;
            if (m_commandEvent)
                event_active(m_commandEvent, 0, 0);
        }
        if (m_thread.joinable())
            m_thread.join();
        DiscardEvents();
    }

    void SessionAuth::DiscardEvents() {
        m_pending.clear();
        if (auto* context = std::exchange(m_context, nullptr))
            redisAsyncFree(context); // 미응답 명령의 콜백을 호출하고 Redis 연결을 해제한다.
        if (m_commandEvent) {
            event_free(m_commandEvent); // 이벤트를 루프에서 제거하고 해제한다.
            m_commandEvent = nullptr;
        }
        if (m_eventBase) {
            event_base_free(m_eventBase); // 이벤트 루프를 관리하는 event_base를 해제한다.
            m_eventBase = nullptr;
        }
    }
}

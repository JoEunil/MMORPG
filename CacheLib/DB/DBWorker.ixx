module;

#include <mutex>
#include <vector>
#include <memory>
#include <atomic>
#include <cstdint>
#include <functional>
#include <thread>
#include <condition_variable>
#include <sstream>
#include <cstddef>
#include <exception>
#include <utility>

export module Cache.DB.Worker;
import Cache.Initializer.Declaration;
import Cache.DB.Config;
import Base.RingQueue;
export import Core.LoggerGlobal;

export namespace Cache {

    template<typename T>
        requires requires(T& conn) { conn.Initialize(); }
    class DBConnectionPool {
        std::vector<T*> m_conns;
        std::mutex m_mutex;

        void Initialize() {
            m_conns.resize(DB_CONN_POOL);
            for (int i = 0; i < DB_CONN_POOL; i++)
            {
                m_conns[i] = new T;
                m_conns[i]->Initialize();
            }
        }
        friend class Initializer;
    public:
        struct ReturnToPool {
            DBConnectionPool* pool;
            void operator()(T* conn) const { if (conn) pool->Return(conn); }
        };
        using ScopedConnection = std::unique_ptr<T, ReturnToPool>;
        ScopedConnection AcquireScoped() { return ScopedConnection(Acquire(), ReturnToPool{ this }); }
        ~DBConnectionPool() {
            for (auto* c : m_conns)
                delete c;
        }
        T* Acquire() {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_conns.empty())
                return nullptr;
            auto res = m_conns.back();
            m_conns.pop_back();
            return res;
        }

        void Return(T* c) {
            if (c == nullptr)
                return;
            std::lock_guard<std::mutex> lock(m_mutex);
            m_conns.push_back(c);
        }

    };

}

export namespace Cache {
	enum class DBEnqueueResult : uint8_t {
		Queued,
		Rejected,
	};

    template<typename T>
        requires requires(T& conn) {
            typename DBConnectionPool<T>;
            conn.ClearResults();
        }
    class DBWorker {
    public:
        enum class FailureReason : uint8_t {
            NotStarted,
            ExecutionUnknown,
        };

    private:
        using Work = std::function<void(T*)>;
        struct QueuedWork {
            Work work;
            std::function<void(FailureReason)> onFailure;
        };
        std::unique_ptr<Base::RingQueue<QueuedWork, DB_WORK_QUEUE_SIZE>> m_queue = std::make_unique<Base::RingQueue<QueuedWork, DB_WORK_QUEUE_SIZE>>();
        std::vector<std::thread> m_threads;

        std::atomic<bool> m_running = false;
        std::mutex m_mutex;
        size_t m_threadPoolSize = 0;
        std::condition_variable m_cv;
        DBConnectionPool<T>* connectionPool = nullptr;

        void Initialize(DBConnectionPool<T>* c, size_t threadPoolSize) {
            std::lock_guard<std::mutex> lock(m_mutex);
            connectionPool = c;
			m_threadPoolSize = threadPoolSize;
        }

        void Start() {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_threads.resize(m_threadPoolSize);
            m_running.store(true, std::memory_order_relaxed);
            for (size_t i = 0; i < m_threadPoolSize; ++i) {
                m_threads[i] = std::thread(&DBWorker::ThreadFunc, this);
            }
        }

        bool IsReady() {
            if (connectionPool == nullptr) {
                Core::sysLogger->LogError("DBWorker", "connectionPool not initilaized", {{"func", __func__}});
                return false;
            }
            if (m_threadPoolSize == 0) {
                Core::sysLogger->LogError("DBWorker", "invalid thread size", {{"func", __func__}});
                return false;
            }
            return true;
        }


        void ThreadFunc() {
            auto tid = std::this_thread::get_id();
            std::stringstream ss;
            ss << tid;
            Core::sysLogger->LogInfo("DBWorker", "DB worker thread started", {{"func", __func__}, {"threadID", ss.str()}});

            while (true)
            {
                QueuedWork work;
                {
                    std::unique_lock<std::mutex> lock(m_mutex);
                    m_cv.wait(lock, [this] {
                        return !m_queue->empty() || !m_running.load(std::memory_order_relaxed);
                        });
                    if (m_queue->empty()) // 큐가 비었는데 깨어남 = running=false → drain 완료, 종료
                        break;
                    if (!m_queue->pop(work))
                        continue;
                }
                ExecuteWork(work);
            }

            Core::sysLogger->LogInfo("DBWorker", "DB worker thread stopped", {{"func", __func__}, {"threadID", ss.str()}});
        }
        void ExecuteWork(const QueuedWork& work) {
            T* conn = connectionPool->Acquire();
            const bool succeeded = TryExecuteWork(work, conn);

            if (conn != nullptr) {
                ClearResults(*conn);
                connectionPool->Return(conn);
            }

            if (!succeeded && work.onFailure) {
                try {
                    work.onFailure(conn == nullptr ? FailureReason::NotStarted : FailureReason::ExecutionUnknown);
                }
                catch (...) {
                    Core::errorLogger->LogError("DBWorker", "failure callback threw", {{"func", __func__}});
                }
            }
        }

        bool TryExecuteWork(const QueuedWork& work, T* conn) {
            if (conn == nullptr) {
                Core::errorLogger->LogError("DBWorker", "work failed", {{"func", __func__}, {"msg", "DB connection pool exhausted"}});
                return false;
            }

            try {
                work.work(conn);
                return true;
            }
            catch (const std::exception& e) {
                Core::errorLogger->LogError("DBWorker", "work failed", {{"func", __func__}, {"msg", e.what()}});
            }
            catch (...) {
                Core::errorLogger->LogError("DBWorker", "work failed with unknown exception", {{"func", __func__}});
            }
            return false;
        }

        void ClearResults(T& conn) {
            try {
                conn.ClearResults();
            }
            catch (const std::exception& e) {
                Core::errorLogger->LogError("DBWorker", "clear results failed", {{"func", __func__}, {"msg", e.what()}});
            }
            catch (...) {
                Core::errorLogger->LogError("DBWorker", "clear results failed with unknown exception", {{"func", __func__}});
            }
        }


        void Stop() {
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (!m_running.exchange(false, std::memory_order_relaxed))
                    return;
            }
            // lost wakeup 방지: 워커가 predicate 평가 후 wait 진입하기 전 틈에
            // notify가 끼면 신호를 놓치고 영원히 잠듦.
            // 락을 잡고 플래그를 바꾸면 그 틈에 끼어들 수 없음.
            m_cv.notify_all();
            for (int i = 0; i < m_threadPoolSize; i++)
            {
                if (m_threads[i].joinable())
                    m_threads[i].join();
            }
        }
        friend class Initializer;
    public:
        ~DBWorker() {
            Stop();
        }

        DBEnqueueResult Enqueue(Work work, std::function<void()> onFailure) {
            return Enqueue(std::move(work), [onFailure = std::move(onFailure)](FailureReason) {
                if (onFailure)
                    onFailure();
            });
        }

        DBEnqueueResult Enqueue(Work work, std::function<void(FailureReason)> onFailure = {}) {
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (m_running.load(std::memory_order_relaxed) && m_queue->push(QueuedWork{.work = std::move(work), .onFailure = std::move(onFailure)})) {
                    m_cv.notify_one();
                    return DBEnqueueResult::Queued;
                }
            }

            Core::errorLogger->LogError("DBWorker", "queue full", {{"func", __func__}});
            return DBEnqueueResult::Rejected;
        }

    };
}

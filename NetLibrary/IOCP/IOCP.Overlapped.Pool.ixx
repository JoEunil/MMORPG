module;

#include <cstdint>

export module Net.IOCP.Overlapped.Pool;
import <atomic>;
import <deque>;
import <mutex>;
import <memory>;
import <vector>;
import Net.Config;
import Net.IOCP.Overlapped;
import Base.FixedObjectPool;
import Core.LoggerGlobal;

export namespace Net {
    class OverlappedExPool {
    public:
        ~OverlappedExPool();

        OverlappedExPool() {
            m_ownedAcceptBuffers.reserve(PREPOSTED_ACCEPTS * 3);
            m_acceptBuffers.reserve(PREPOSTED_ACCEPTS * 3);
            for (int i = 0; i < PREPOSTED_ACCEPTS * 3; i++) {
                m_ownedAcceptBuffers.push_back(std::unique_ptr<char[]>(new char[ACCEPT_BUFFER_SIZE]));
                m_acceptBuffers.push_back(m_ownedAcceptBuffers.back().get());
            }
        }

        STOverlappedEx* Acquire();
        void Return(STOverlappedEx*);
        char* AcquireAcceptBuffer() {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_acceptBuffers.empty()) {
                return nullptr;
            }
            auto buf = m_acceptBuffers.back();
            m_acceptBuffers.pop_back();
            return buf;
        }
        void ReturnAcceptBuf(char*  buf) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_acceptBuffers.push_back(buf);
        }
        size_t GetPoolSize() const {
            return m_fixedPool.GetPoolSize();
		}

    private:
        Base::FixedObjectPool<STOverlappedEx, OVERLAPPEDPOOL_SIZE> m_fixedPool;
        std::atomic<bool> m_exhausted = false;
        // 정책: accept 버퍼는 소유 목록과 빌려줄 목록을 나눈다. 빌려준 채 돌아오지 않은 버퍼도 풀이 소멸할 때 해제한다.
        std::vector<std::unique_ptr<char[]>> m_ownedAcceptBuffers; // storage
        std::vector<char*> m_acceptBuffers;  // free list
        std::mutex m_mutex;
    };
}

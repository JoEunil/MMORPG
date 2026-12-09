module;

#include <atomic>
#include <deque>
#include <mutex>
#include <memory>
#include <cstdint>
#include <vector>

export module Net.OverlappedExPool;
import Net.Initializer.Declaration;
import Net.Config;
import Net.STOverlappedEx;
import Base.FixedObjectPool;
export import Core.LoggerGlobal;

export namespace Net {
    class OverlappedExPool {
        Base::FixedObjectPool<STOverlappedEx, OVERLAPPEDPOOL_SIZE> m_fixedPool;
        std::atomic<bool> m_exhausted = false;

        std::vector<std::unique_ptr<char[]>> m_ownedAcceptBuffers;
        std::vector<char*> m_acceptBuffers;
        std::mutex m_mutex;

        ~OverlappedExPool();
        bool IsReady() const {
            if (m_acceptBuffers.empty()) {
                Core::sysLogger->LogError("OverlappedExPool", "m_acceptBuffers not initialized", {{"func", __func__}});
                return false;
            }
            if (m_fixedPool.GetPoolSize() < OVERLAPPEDPOOL_SIZE / 2) {
                Core::sysLogger->LogError("OverlappedExPool", "m_fixedPool not initialized", {{"func", __func__}});
                return false;
			}
            return true;
        }
        friend class Initializer;
    public:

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
    };
}

module;
#include <vector>
#include <atomic>
#include <memory>
#include <new>

export module Base.FixedObjectPool;
export import Base.SpinLockGuard;

export namespace Base {
    template<typename T, size_t Size>
    class FixedObjectPool {
        struct alignas(T) Slot { unsigned char data[sizeof(T)]; };  // 생성자 호출 없이 메모리 예약하기 위함.
        std::unique_ptr<Slot[]> m_storage;
        std::vector<T*> freeList;
        alignas(std::hardware_destructive_interference_size) mutable std::atomic_flag lock; // 임계영역이 극단적으로 짧은 케이스, mutex보다 spin lock이 적절함.

        char padding[std::hardware_destructive_interference_size - sizeof(std::atomic_flag)];
    public:
        template<typename... Args>
        explicit FixedObjectPool(const Args&... args)
            : m_storage(std::make_unique<Slot[]>(Size)) {
            freeList.reserve(Size);
            try {
                for (size_t i = 0; i < Size; i++)
                    freeList.push_back(::new (&m_storage[i]) T(args...)); // 주소에 생성자 호출 placement new
            }
            catch (...) {
                // 생성에 실패한 풀의 소멸자는 호출되지 않으므로 완료된 객체만 정리한다.
                for (auto it = freeList.rbegin(); it != freeList.rend(); ++it)
                    (*it)->~T();
                throw;
            }
        }

        ~FixedObjectPool() {
            for (size_t i = 0; i < Size; i++)
                reinterpret_cast<T*>(&m_storage[i])->~T(); // 소멸자 쓰려면 Slot을 T로 캐스팅 필요.
        }

        T* Allocate() {
            SpinLockGuard lockGuard(lock);
            if (freeList.empty())
                return nullptr;
            auto ptr = freeList.back();
            freeList.pop_back();
            return ptr;
        }

        void Deallocate(T* ptr) {
            SpinLockGuard lockGuard(lock);
            freeList.push_back(ptr);
        }

        size_t GetPoolSize() const {
            SpinLockGuard lockGuard(lock);
			return freeList.size();
        }
    };
}

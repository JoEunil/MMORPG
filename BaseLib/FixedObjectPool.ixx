module;

export module Base.FixedObjectPool;
import <vector>;
import <atomic>;
import <memory>;
import <new>;
import Base.SpinLockGuard;

export namespace Base {
    // 정책: 생성자에서 T를 Size개 미리 만들고, 풀이 소멸할 때까지 해제하지 않고 재사용한다. 반환해도 소멸자를 부르지 않으며, 비어 있으면 nullptr을 반환한다.
    // 동기화: freeList는 spin lock으로 보호한다. 임계 구역이 포인터 하나를 넣고 빼는 정도로 짧아서 mutex보다 spin lock이 낫다.
    template<typename T, size_t Size>
    class FixedObjectPool {
    public:
        template<typename... Args>
        explicit FixedObjectPool(const Args&... args)
            : m_storage(std::make_unique<Slot[]>(Size)) {
            freeList.reserve(Size);
            try {
                for (size_t i = 0; i < Size; i++)
                    freeList.push_back(std::construct_at(reinterpret_cast<T*>(m_storage[i].data), args...));
            }
            catch (...) {
                // 제약: 생성자에서 예외가 나면 풀의 소멸자가 불리지 않으므로, 이미 만든 객체만 여기서 정리한다.
                for (auto it = freeList.rbegin(); it != freeList.rend(); ++it)
                    std::destroy_at(*it);
                throw;
            }
        }

        FixedObjectPool(const FixedObjectPool&) = delete;
        FixedObjectPool& operator=(const FixedObjectPool&) = delete;
        FixedObjectPool(FixedObjectPool&&) = delete;
        FixedObjectPool& operator=(FixedObjectPool&&) = delete;

        ~FixedObjectPool() {
            // 제약: Slot 주소를 캐스트한 포인터는 표준상 여전히 바이트 배열을 가리키므로, launder로 그 자리의 T를 가리키게 한 뒤 소멸자를 부른다.
            for (size_t i = 0; i < Size; i++)
                std::destroy_at(std::launder(reinterpret_cast<T*>(m_storage[i].data)));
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

    private:
        struct alignas(T) Slot { unsigned char data[sizeof(T)]; };  // 생성자 호출 없이 메모리만 예약
        std::unique_ptr<Slot[]> m_storage;
        std::vector<T*> freeList;
        alignas(std::hardware_destructive_interference_size) mutable std::atomic_flag lock;

        char padding[std::hardware_destructive_interference_size - sizeof(std::atomic_flag)];
    };
}

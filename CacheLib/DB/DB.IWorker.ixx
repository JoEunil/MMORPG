module;

#include <cstdint>

export module Cache.DB.IWorker;
import <functional>;
import <utility>;

export namespace Cache {
    enum class DBEnqueueResult : uint8_t {
        Queued,
        Rejected,
    };

    enum class DBFailureReason : uint8_t {
        NotStarted,
        ExecutionUnknown,
    };

    template<typename T>
    class IDBWorker {
    public:
        using Work = std::function<void(T*)>;
        using FailureReason = DBFailureReason;

        virtual ~IDBWorker() = default;
        virtual DBEnqueueResult Enqueue(Work work, std::function<void(FailureReason)> onFailure = {}) = 0;

        DBEnqueueResult Enqueue(Work work, std::function<void()> onFailure) {
            return Enqueue(std::move(work), [onFailure = std::move(onFailure)](FailureReason) {
                if (onFailure)
                    onFailure();
            });
        }
    };
}

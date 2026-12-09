module;

#include <chrono>
#include <memory>
#include <string>

export module Cache.Initializer;
import Cache.Config;
export import Core.Interface.IMessagePool;
export import Core.Interface.ICacheResponseWriter;
export import Core.Interface.IDurableLog;
export import Core.Interface.IMessageQueue;
export import Core.Interface.ICachedClock;
export import Core.Interface.IInventoryOperations;
export import Core.Interface.IProfileCache;
export import Core.LoggerGlobal;

export namespace Cache {
    // The components are defined in the implementation unit, so they can import this module to befriend Initializer.
    class Initializer {
        struct Components;
        std::unique_ptr<Components> m;

    public:
        explicit Initializer(std::chrono::milliseconds walFsyncInterval = DEFAULT_WAL_FSYNC_INTERVAL,
            std::string walPrefix = "redo");
        ~Initializer();

        void Initialize(Core::ICachedClock* clock);
        void InjectDependencies(Core::IMessageQueue* sendMQ, Core::IMessagePool& messagePool,
            const Core::ICacheResponseWriter& responseWriter, Core::IDurableLog* durableLogger = nullptr);
        void Start();
        bool CheckReady();
        void Shutdown();
        Core::IMessageQueue* GetMessageQueue();
        Core::IInventoryOperations* GetInventoryOperations();
        Core::IProfileCache* GetProfileCache();
    };
}

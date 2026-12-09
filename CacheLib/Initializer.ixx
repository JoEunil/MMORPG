module;

#include <chrono>
#include <memory>
#include <string>

export module Cache.Initializer;
import Cache.Config;
import Core.Interface.IMessagePool;
import Core.Interface.ICacheResponseWriter;
import Core.Interface.IDurableLog;
import Core.Interface.IMessageQueue;
import Core.Interface.ICachedClock;
import Core.Interface.IInventoryOperations;
import Core.Interface.IProfileCache;
import Core.LoggerGlobal;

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

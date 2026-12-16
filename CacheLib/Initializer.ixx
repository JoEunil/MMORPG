module;


export module Cache.Initializer;
import <chrono>;
import <memory>;
import <string>;
import Core.Data.Item;
import Cache.Config;
import Core.Interface.IMessagePool;
import Core.Interface.ICacheResponseWriter;
import Core.Interface.IDurableLog;
import Core.Interface.IMessageQueue;
import Core.Interface.ICachedClock;
import Core.Interface.IInventoryOperations;
import Core.Interface.IProfileCache;
export import :Relay; // :Relay exports no declarations; the relay stays hidden

export namespace Cache {
    // 정책: 컴포넌트는 구현 단위의 Components에 모아 감추고 힙에 둔다. 생성 시 DB에 연결하고 WAL을 재생한다.
    class Initializer {
        struct Components;
        std::unique_ptr<Components> m;

    public:
        // durableLogger가 없으면 CheckReady()가 실패한다. CheckReady()를 부르지 않는 테스트만 생략한다.
        Initializer(Core::ICachedClock& clock, Core::IMessagePool& messagePool,
            const Core::ICacheResponseWriter& responseWriter, const Data::ItemTable& items, Core::IDurableLog* durableLogger = nullptr,
            std::chrono::milliseconds walFsyncInterval = DEFAULT_WAL_FSYNC_INTERVAL, std::string walPrefix = "redo");
        ~Initializer();

        void InjectDependencies(Core::IMessageQueue* sendMQ);
        void Start();
        bool CheckReady();
        void Shutdown();
        Core::IMessageQueue* GetMessageQueue();
        Core::IInventoryOperations* GetInventoryOperations();
        Core::IProfileCache* GetProfileCache();
    };
}

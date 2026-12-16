module;

export module Cache.Persistence.IFlushQueue;
import <memory>;
import Cache.Storage;
import Cache.Persistence.FlushCommand;

export namespace Cache {
    class IFlushQueue {
    public:
        virtual ~IFlushQueue() = default;
        virtual FlushEnqueueResult EnqueueFlushQ(std::unique_ptr<FlushCommand> command) = 0;
        // 큐가 비고 진행 중인 DBWrite도 끝날 때까지 블록한다. 워커가 살아 있는 동안(= Stop() 이전)에만 의미가 있다.
        virtual void WaitUntilDrained() = 0;
    };
}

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
        // 큐가 비고 실행 중인 기록도 끝날 때까지 기다린다. DB 응답이 늦으면 그만큼 기다리며, Stop() 뒤에는 바로 돌아온다.
        virtual void WaitUntilDrained() = 0;
    };
}

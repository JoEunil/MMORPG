export module Cache.Message.ResponseSender;
import Cache.Config;
import Base.Queue.BackPressurePolicy;
import Core.Interface.ICacheResponseWriter;
import Core.Interface.IMessagePool;
import Core.Interface.IMessageQueue;
import Core.LoggerGlobal;
import Core.Cache.Message.Types;
import Core.Interface.IMessage;

export namespace Cache {
    class CacheResponseSender {
        Core::IMessageQueue& messageQ;
        const Core::ICacheResponseWriter& writer;
        Core::IMessagePool& messagePool;

    public:
        CacheResponseSender(Core::IMessageQueue& queue, const Core::ICacheResponseWriter& responseWriter, Core::IMessagePool& pool)
            : messageQ(queue), writer(responseWriter), messagePool(pool) {
        }
        enum class Result { Queued, PoolExhausted, Rejected, AppendedToRecoveryLog };

        template<typename Body>
            requires requires(const Core::ICacheResponseWriter& responseWriter, Core::IMessage& message,
                              Core::MsgHeader header, const Body& body) {
                responseWriter.WriteResponse(message, header, body);
            } && (sizeof(Core::MsgStruct<Body>) <= MESSAGE_LEN)
        Result Send(Core::MsgHeader header, const Body& body) const {
            auto message = messagePool.AcquireScoped();
            if (!message)
                return Result::PoolExhausted;
            if (!writer.WriteResponse(*message, header, body))
                return Result::Rejected;
            switch (messageQ.EnqueueMessage(message.get())) {
            case Base::EnqueueResult::Queued: return Result::Queued;
            case Base::EnqueueResult::Rejected: return Result::Rejected;
            case Base::EnqueueResult::AppendedToRecoveryLog: return Result::AppendedToRecoveryLog;
            }
            return Result::Rejected;
        }
    };
}

export module Cache.Message.ResponseSender;
import Cache.Config;
import Base.Queue.BackPressurePolicy;
import Core.Interface.ICacheResponseWriter;
import Core.Interface.IMessageQueue;
import Core.Cache.Message;
import Core.Cache.Message.Types;
import Core.Interface.IMessage;

export namespace Cache {
    class CacheResponseSender {
    public:
        CacheResponseSender(Core::IMessageQueue& queue, const Core::ICacheResponseWriter& responseWriter)
            : messageQ(queue), writer(responseWriter)
        {}
        enum class Result { Queued, Rejected, AppendedToRecoveryLog };

        template<typename Body>
            requires requires(const Core::ICacheResponseWriter& responseWriter, Core::IMessage& message, Core::MsgHeader header, const Body& body) {
                responseWriter.WriteResponse(message, header, body);
            } && (sizeof(Core::MsgStruct<Body>) <= MESSAGE_LEN)
        Result Send(Core::MsgHeader header, const Body& body) const {
            Core::StackMessage<sizeof(Core::MsgStruct<Body>)> message;
            if (!writer.WriteResponse(message, header, body))
                return Result::Rejected;
            switch (messageQ.EnqueueMessage(&message)) {
            case Base::EnqueueResult::Queued: return Result::Queued;
            case Base::EnqueueResult::Rejected: return Result::Rejected;
            case Base::EnqueueResult::AppendedToRecoveryLog: return Result::AppendedToRecoveryLog;
            }
            return Result::Rejected;
        }

    private:
        Core::IMessageQueue& messageQ;
        const Core::ICacheResponseWriter& writer;
    };
}

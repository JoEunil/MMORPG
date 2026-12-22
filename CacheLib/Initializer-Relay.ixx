module;

export module Cache.Initializer:Relay;
import Base.Queue.BackPressurePolicy;
import Core.Interface.IMessage;
import Core.Interface.IMessageQueue;
import Core.LoggerGlobal;

namespace Cache {
    // 정책: Core는 Cache보다 늦게 만들어지므로, 응답 송신자는 중계 객체를 받고 실제 큐는 InjectDependencies에서 연결한다.
    class MessageQueueRelay : public Core::IMessageQueue {
    public:
        void Bind(Core::IMessageQueue* target) { m_target = target; }
        bool IsBound() const {
            if (m_target == nullptr) {
                Core::sysLogger->LogError("Initializer", "send message queue not bound", {{"func", __func__}});
                return false;
            }
            return true;
        }
        Base::EnqueueResult EnqueueMessage(const Core::IMessage* msg) override {
            return m_target->EnqueueMessage(msg);
        }

    private:
        Core::IMessageQueue* m_target = nullptr;
    };
}

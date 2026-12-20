export module Core.Interface.IMessageQueue;

import Core.Interface.IMessage;
import Base.Queue.BackPressurePolicy;

export namespace Core {
	class IMessageQueue {
	public:
		virtual ~IMessageQueue() = default;
        // Queued: 큐에 넣었다. 처리가 끝났다는 뜻은 아니다.
        // AppendedToRecoveryLog: 큐 대신 복구 로그에 남겼다. 디스크 flush 완료는 보장하지 않는다.
        // Rejected: 호출자가 자신의 실패 정책을 적용한다.
		virtual Base::EnqueueResult EnqueueMessage(const IMessage* m) = 0;
	};
}

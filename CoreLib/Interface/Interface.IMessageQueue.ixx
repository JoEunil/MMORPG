export module Core.Interface.IMessageQueue;

import Core.Interface.IMessage;
import Base.Queue.BackPressurePolicy;

export namespace Core {
	class IMessageQueue {
	public:
		virtual ~IMessageQueue() = default;
        // Queued: 실행 큐 접수.
        // AppendedToRecoveryLog: 큐 대신 복구 로그에 추가됨. 디스크 flush 완료는 보장하지 않는다.
        // 호출자는 처리 완료와 구분하며, Rejected일 때 기존 실패 정책을 적용한다.
		virtual Base::EnqueueResult EnqueueMessage(const IMessage* m) = 0;
	};
}

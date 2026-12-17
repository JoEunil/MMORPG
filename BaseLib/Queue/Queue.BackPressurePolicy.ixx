module;
#include <cstdint>

export module Base.Queue.BackPressurePolicy;

export namespace Base {
	// 정책: 포화 시 Droppable은 기본 큐까지만, Important는 defer 큐까지, DurableOnOverflow는 복구 로그까지 시도한다.
	enum class Priority : uint8_t {
		Droppable = 0,
		Important = 1,
		DurableOnOverflow = 2
	};

    enum class EnqueueResult : uint8_t {
        Queued,
        Rejected,
        AppendedToRecoveryLog // 복구 로그에 추가됨. 디스크 flush는 비동기로 수행한다.
    };
}

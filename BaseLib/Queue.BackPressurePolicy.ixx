module;
#include <cstdint>

export module Base.Queue.BackPressurePolicy;

export namespace Base {
	// 큐가 넘칠 때 어디까지 시도하는지: Droppable은 기본 큐, Important는 defer 큐, DurableOnOverflow는 복구 로그까지.
	enum class Priority : uint8_t {
		Droppable = 0,
		Important = 1,
		DurableOnOverflow = 2
	};

    enum class EnqueueResult : uint8_t {
        Queued,              // Accepted by an execution queue; not yet processed.
        Rejected,
        AppendedToRecoveryLog // 큐 대신 복구 로그에 추가됨. 디스크 flush는 비동기다.
    };
}

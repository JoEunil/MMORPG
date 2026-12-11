# SPMC Triple Buffer

## 1. 개요
Zone 워커가 발행하는 Cell별 전송 대상 목록을 Broadcast 워커가 Triple Buffer로 읽는다. 자료구조는 단일 Writer·다중 Reader(SPMC)를 지원한다.

현재 서버는 송신 순서를 지키려고 같은 Zone의 작업을 같은 Broadcast 워커에 배정한다. Zone당 Reader는 하나이며, 워커 하나가 여러 Zone을 맡을 수 있다. 아래의 다중 Reader 설명과 벤치마크는 자료구조 자체를 다룬다.

### 현재 CoreLib 연결

- **발행:** `ZoneState`가 소유한 `ZoneSnapshotPublisher`는 Cell별 세션 ID 목록·Triple Buffer·쓰기 슬롯을 관리한다. 담당 Zone 워커에서 목록을 발행한다.
- **조회:** `BroadcastThreadPool`은 `ISessionSnapshotReader`로 읽기 뷰를 받는다. 인터페이스는 `ZoneEventRouter`가 구현하므로 Broadcast가 `SessionManager`나 가변 `ZoneState`를 직접 참조하지 않는다.
- **수명:** 읽기 뷰는 전송 작업 범위에서 유지한다. 종료 시 Zone 워커와 Broadcast 워커를 모두 멈춘 뒤 Router 소유의 상태와 버퍼를 파괴한다.

전체 구조는 [서버 설계 결정의 컴포넌트 연결](DesignDecisions.md#26-컴포넌트-연결)에 정리했다.

## 2. 기본 구조
버퍼 3개를 돌려 쓴다. Writer는 쓰기 버퍼를 독점해 수정하고, Reader는 완성된 버퍼를 읽는다. 버퍼 교체는 뮤텍스 없이 atomic 플래그와 CAS로 조정한다.

## 3. 초기 도입 배경

### 시스템 요구사항
- 시나리오: Zone 스레드(Writer)가 브로드캐스트 패킷을 생성하여 ThreadPool(Reader)로 넘김.
- 제약 사항: 패킷에는 전송 대상 정보가 없으므로, Worker 스레드는 다시 Zone에서 '전송 대상 목록'을 받아와야 함.
- 구조: SPMC (Single Producer - Multiple Consumer)
	- Writer: 개별 Zone 스레드 (1개)
	- Reader: 브로드캐스트 ThreadPool (N개, 공유됨)

### 송신 순서 처리 계획과 변경

처음에는 여러 Zone의 전송 작업을 공유 워커 풀에서 처리하고, 같은 Zone의 전송 대상 목록도 여러 워커가 동시에 읽도록 설계했다. SPMC Triple Buffer는 이 읽기 구조를 지원하기 위해 구현했다.  
이 구조에서는 같은 Zone의 송신 순서가 바뀔 수 있어, [초기 부하 시험과 변경 과정](../testing/DummyTest.md#2-초기-시험--1000명-접속-실패와-원인-재분석)에서는 패킷에 seq를 붙여 클라이언트가 순서를 맞추도록 계획했다.
다시 검토해 보니 seq를 넣으면 자주 보내는 Delta 패킷이 커지고 클라이언트 처리도 늘었다. 같은 Zone의 작업을 같은 Broadcast 워커 큐로 보내면 서버에서 순서를 지킬 수 있어, 그쪽이 더 단순하다고 판단했다. 그 결과 Zone별 reader는 하나가 되었지만 Writer와 Reader는 여전히 다른 스레드라 Triple Buffer 구조는 유지했다. 기존 SPMC 구현과 검증 기록도 그대로 두었다.  

### 설계 요구사항
1. 동기화 방식: 고정된 버퍼를 재사용하면서 Zone의 쓰기와 브로드캐스트의 읽기를 분리하기 위해 Triple Buffer를 선택했다. Mutex 기반 방식과의 성능 우열은 이 경로에서 별도로 비교 측정하지 않았다.
1. 데이터 일관성: 전송 도중 데이터가 변경되면 안 되며, 항상 '특정 시점에 완성된' 스냅샷이 필요.
1.  메모리 효율성 (vs Object Pool):
	- Object Pool은 수천 개의 스냅샷 객체를 관리해야 하며 Pool 고갈 시 메모리 추가 할당을 해야함.
	- Triple Buffer는 고정된 3개의 버퍼만 재사용하므로 메모리가 안정적임.

## 4. 구현 히스토리
### 1차 구현
Rust 포럼의 [SPMC Triple Buffering](https://users.rust-lang.org/t/spmc-buffer-triple-buffering-for-multiple-consumers/10118) 개념을 참고해 구현했다.

__구현 코드__
```cpp
template <typename T>
	class TripleBuffer {
		T* back;
		std::atomic<uint8_t> dirty; // 0: readable, 1: swap , 2: dirty
	public:
		void Init(T* b) {
			back = b;
		}
		void Write(T*& write) {
			while (true) {
				uint8_t exp = dirty.load(std::memory_order_relaxed);
				if (exp == 1) 
					continue;
				if (dirty.compare_exchange_weak(exp, 1, std::memory_order_acquire, std::memory_order_relaxed))
					break;
			}
			std::swap(back, write);
			dirty.store(0, std::memory_order_release);
		}
		bool Read(T*& read) {
			uint8_t exp = 0;
			if (!dirty.compare_exchange_strong(exp, 1,
				std::memory_order_acquire, std::memory_order_relaxed)) {
				return false; 
			}
			std::swap(back, read);
			dirty.store(2, std::memory_order_release);  
			return true;
		}

	};
```

__문제점__  

초기 구현을 여러 Worker가 공유하는 Reader 풀에 적용하자 두 가지 문제가 드러났다.
- 한 번에 Reader 하나만 읽을 수 있어, 다른 Reader는 다음 write까지 작업을 처리하지 못한다.
- 여러 Zone이 ThreadPool을 공유하므로, Worker의 로컬 버퍼가 지금 처리하는 Zone의 버퍼가 아닐 수 있다.


### 2차 개선 버전

![이미지 로드 실패](../../../images/TripleBuffer.png)

Double Back-Buffer 구조와 Ref-Counting을 도입하여 RCU(Read-Copy-Update) 스타일로 개선했다.

> 설계 대상은 SPMC다. CAS로 writer 권한을 직렬화하므로 여러 writer가 동시에 호출해도 data race는 발생하지 않지만, 다중 writer의 진행 보장이나 성능까지 설계 목표로 삼지는 않는다.

#### 진행 보장과 bounded spin

현재 스왑 경로는 CAS로 `0x8000` 비트를 획득한 뒤 일반 포인터인 `back1`과 `back2`를 교환한다. 이 임계구역에서 권한을 가진 스레드가 선점되면 다른 스레드는 flag가 해제될 때까지 재시도해야 하므로, 엄밀한 lock-free 진행 보장은 없다.  
Writer는 정상적인 짧은 경합에서는 CAS를 반복하되, 12회 연속 실패하면 `std::this_thread::yield()`로 다른 스레드에 실행 기회를 넘긴다. reader가 swap 권한을 가진 채 선점됐을 때 writer의 연속 스핀을 제한한다. SPMC 벤치마크에서 측정한 contended spin p99의 최댓값 8에 50% 여유를 두어 12를 선택했다. 측정 조건과 throughput 영향은 [Triple Buffer 성능 벤치마크](../testing/Benchmark_TripleBuffer.md)에 정리했다.

#### 검토한 대안: 인덱스 패킹

고정된 세 버퍼를 배열로 관리하고 `back1`과 `back2`의 역할을 포인터 대신 슬롯 인덱스로 표현한 뒤, 두 인덱스와 reader count 등의 상태를 하나의 atomic 정수에 패킹하는 방법을 검토했다. 이 방식은 역할 교환을 CAS 한 번의 최종 상태 전이로 끝낼 수 있어, `0x8000`을 획득한 스레드가 포인터 교환 도중 선점되는 중간 상태를 제거할 수 있다.  
다만 이는 flag 표현만 바꾸는 국소 최적화가 아니라 버퍼 소유권 모델과 API를 함께 바꾸는 별도 설계다. 현재 API는 caller가 writer 포인터를 소유하고 `Write(T*& write)`를 통해 `back1`과 교환하지만, 인덱스 방식에서는 Triple Buffer가 세 슬롯을 모두 관리하고 caller도 포인터 대신 슬롯이나 전용 handle을 통해 접근해야 한다. Reader 역시 선택한 shared 슬롯이 모든 참조의 반납 전까지 writer에게 재사용되지 않도록 wrapper 수명과 reader count를 슬롯 역할에 정확히 묶어야 한다.  
이 계약을 지키면 안전하게 구현할 수 있지만 상태 전이와 소유권 규칙의 검증 부담이 커진다. 별도 SPMC 벤치마크에서는 정상 경합이 p99 8회 안에 끝났고, 드문 장기 stall의 CPU 소모는 bounded spin으로 제한했다. 이는 다중 reader 조건의 측정이며, 현재 Zone별 단일 reader인 Broadcast 경로에서 같은 경합이 발생한다는 의미는 아니다. 인덱스 방식은 별도 설계 대안으로 남긴다.


__핵심 아이디어__

- 버퍼 역할의 재정의 (3-Buffer System)
	- Writer (Local): producer 스레드가 독점적으로 작성 중인 버퍼.
	- Back1 (Staging Area): Writer가 작성을 완료하고 대기하는 Staging Area. 
	- Back2 (Shared Area): 모든 Reader가 참조하는 Shared Area.
- Reader 주도 업데이트: Reader가 접근할 때 Back1에 최신 데이터가 있다면 Back2로 Swap 시키고 읽는다.

__사용한 기술__   

BitPacking(최신 구조, uint16_t)
- 상위 2비트: 상태 표시
	1. 최상위 비트 (0x8000): Write와 back 포인터 swap 시 잠금
	2. 상위 2번째 비트 (0x4000): back2가 최신 상태인지 표시;
- 하위 14비트: Reader count


RAII 패턴을 통한 안전한 반납
- Reader가 사용을 완료한 후 참조 카운트 감소를 위해 ReadDone() 이라는 완료 메서드를 호출해야함.
- BufferReader라는 객체를 정의하여 스코프를 벗어날 때 반납이 이루어지도록 처리.

__동작__  
1. Write
	- CAS로 권한 획득하고 최상위 비트 마킹(0x8000)
	- back1과 write 포인터 스왑
	- 상위 2비트 0으로 하면서 unlock
		- 잠금해제, back2 포인터가 최신 상태가 아님을 표시
1. Read
	- flag ==0 
		- back1-back2 스왑
		- back2 포인터 최신상태 마킹 (0x4000)
		- read counter 1 표시
	- flag & 0x8000 - 재시도
	- 나머지 경우 - read counter 증가
	- Read 끝나면 RAII로 reader count 감소
	
	
__의사 코드__
```
flag (16bit)
┌───────┬───────┬───────────────┐
│ 8000  │ 4000  │ 3FFF (reader) │
│ write │ fresh │ read count    │
└───────┴───────┴───────────────┘

Write:
  CAS -> set 8000
  swap(back1, write)
  CAS -> unset 8000 + unset 4000

Read:
  CAS loop:
    0          -> swap(back1, back2), set 4000 + count=1
    &8000 != 0 -> block
    else       -> count++
```

[TripleBuffer.ixx](../../../BaseLib/TripleBuffer.ixx)

## 5. 적용 조건 및 참고
이 자료구조는 actor 모델에서 actor 내부상태를 외부 reader에 동기화 할 때 유용하게 사용할 수 있다.   
- 짧은 읽기 참조 (패킷 생성, 포인터 복사 수준)
- 최신 스냅샷만 필요한 경우

- [Triple Buffer 성능 벤치마크](../testing/Benchmark_TripleBuffer.md) — spin 분포, `maxSpin = 12` 선택 근거 및 throughput 비교
- [TripleBuffer.ixx](../../../BaseLib/TripleBuffer.ixx)



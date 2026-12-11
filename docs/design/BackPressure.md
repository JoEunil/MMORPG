# Back Pressure

## 1. 개요

**요약.** 작업을 `Droppable`·`Important`·`DurableOnOverflow`로 나눠, 큐 포화 시 버릴 작업, defer로 보존할 작업, 복구 로그까지 남길 작업을 큐 내부 정책으로 처리하는 공통 큐다.  
**현재 상태.** `BlockingBackPressureQueue`와 `NonBlockingBackPressureQueue`로 구현해 Zone·Chat·NonSimulation·Cache InMemory 큐에서 사용한다. Worker별 선택 기준은 Work Queue Policy를 따른다.

서버는 병목이 발생하면 일부 작업을 버려서 핵심 처리를 유지한다. 다만 세션 종료나 메모리 상태 저장처럼 유실할 수 없는 작업까지 같은 방식으로 처리할 수는 없다.
처음에는 일반 작업을 drop하고 중요한 작업만 호출부에서 재시도하였다. 이후 작업을 `Droppable`과 `Important`로 나누고, 중요한 작업의 처리 경로를 queue 내부 정책으로 옮겼다.

## 2. 도입 배경

기존에는 병목 처리 방식이 경로마다 달랐다.

- 일반 작업은 queue가 가득 차면 drop하였다.
- Disconnect는 `yield + 최대 재시도 횟수 + 실패 로그`로 처리하였다.
- WAL은 별도의 degraded mode를 사용하였다.

중요 작업마다 재시도와 실패 처리를 추가하면 같은 코드가 반복되고, 새로운 경로를 추가할 때 유실 정책을 빠뜨리기 쉽다. 이를 줄이기 위해 입력의 중요도를 나누고 primary queue와 defer queue를 사용하는 정책으로 일반화하였다.

`Important`는 먼저 처리한다는 뜻이 아니다. 병목 상황에서도 바로 버리지 않고 defer queue로 넘긴다는 의미다.
`DurableOnOverflow`는 `Important`처럼 defer까지 사용하고, defer도 가득 차면 복구 로그에 남긴다. 사라지면 안 되는 상태 저장에만 쓴다.

## 3. 공통 정책

두 queue는 다음 규칙을 공유한다.

1. 정상 상태에서는 모든 작업을 primary queue에 넣는다.
2. 병목 상태의 `Droppable` 작업은 버린다.
3. 같은 상태의 `Important`·`DurableOnOverflow` 작업은 defer queue에 넣는다.
4. Defer queue까지 가득 차면 `DurableOnOverflow` 작업만 등록된 durable log 콜백을 호출한다. 기록에 성공하면 `AppendedToRecoveryLog`를 반환한다. 콜백이 없거나 실패하면, 또는 `Important` 작업이면 `Rejected`를 반환한다.

Primary와 defer는 모두 고정 용량 큐다.

두 queue 사이의 전역 FIFO는 보장하지 않는다. 순서가 중요한 작업은 sequence 검증이나 최신 상태 우선 처리처럼 별도의 수렴 규칙이 필요하다.

## 4. Non-Blocking 방식

`NonBlockingBackPressureQueue`의 primary와 defer는 `MPMCQueue`를 사용한다. Consumer는 작업을 기다리지 않고 polling한다.

### Normal

- 모든 입력을 primary queue에 넣는다.
- Primary queue가 가득 차면 degraded mode로 전환한다.

### Degraded

- Droppable 입력은 버린다.
- Important 입력은 defer queue에 넣는다.
- 일반 작업은 `Enqueue()`, 보존할 작업은 `EnqueueDeferred()`로 호출한다. 각각 `Droppable`과 `Important`를 선택하며, 정상 상태에서는 둘 다 primary 용량을 먼저 사용한다.
- Consumer는 primary queue를 먼저 비운 뒤 defer queue를 처리한다.
- 두 queue가 모두 비면 normal 상태로 복구한다.

Non-Blocking consumer는 두 queue를 계속 확인하므로 비어 있는 시점을 기준으로 degraded 상태를 복구할 수 있다. 복구 전환과 늦은 defer publish가 겹칠 수 있어 normal 상태에서도 defer queue를 먼저 확인한다.

## 5. Blocking 방식

`BlockingBackPressureQueue`는 `MPMCQueue`와 `DrainableSemaphore`를 결합한 BlockingQueue 구성을 사용한다. Producer의 enqueue는 대기하지 않고, consumer는 처리할 작업이 없으면 semaphore에서 block된다.

Primary와 defer가 하나의 semaphore를 공유하며, consumer는 permit을 획득한 뒤 defer queue를 먼저 확인한다. 종료 시에는 설정에 따라 남은 작업을 처리하는 Drain과 즉시 중단하는 HardStop을 선택한다.

Blocking 방식은 degraded 상태를 유지하지 않는다. Consumer가 block되는 구조에서 degraded 복구까지 관리하려면 queue publish, permit, 상태 전환을 함께 동기화해야 한다. 대신 primary queue가 가득 찬 순간에만 Droppable을 버리고 Important를 defer queue로 보낸다.

`Stop()`은 모든 producer의 입력이 끝난 뒤 호출한다. Stop과 Enqueue의 동시 실행 및 Stop 이후 Enqueue는 지원하지 않는다.

## 6. 서버 적용

Chat은 Non-Blocking 방식을 사용한다. 일반 Chat과 session lifecycle은 Droppable, Zone Join과 Leave는 Important로 분류한다. Primary와 defer 사이의 순서 역전은 session별 Zone sequence로 걸러낸다.

Cache InMemory와 NonSimulation은 Blocking 방식을 사용한다.

- Cache InMemory는 캐릭터 상태 저장과 골드 입금을 `DurableOnOverflow`로 분류하고, 나머지 알려진 요청은 Droppable로 처리한다.
- Cache InMemory가 `DurableOnOverflow` 작업을 큐에 넣을 수 없으면 Core의 복구 WAL에 추가한다. 메시지 풀 부족, 수신 버퍼 용량 부족, 두 큐 포화, 큐가 멈춘 뒤의 요청이 해당한다. 추가에 성공하면 `AppendedToRecoveryLog`를 반환한다.
- 별도 Core 워커가 20ms 간격과 정상 종료 시점에 디스크 flush를 시도한다. 추가 후 다음 flush까지는 OS 버퍼에만 있으므로 그 사이 OS나 전원이 꺼지면 사라진다. 재시작 후 DB에 자동으로 다시 반영하지 않는다(수동).
- 복구 WAL 기록까지 실패하면 호출부가 마지막 오류 로그를 남긴다. 캐릭터 상태는 메시지 바이트를 함께 남긴다. 서버는 복구 WAL을 열지 못하면 시작하지 않는다.
- NonSimulation은 Disconnect와 LobbyReturn을 Important로 분류하고, defer까지 가득 차면 호출 스레드에서 해당 핸들러를 실행한다.
- 필드 캐릭터의 접속 종료는 Zone마다 둔 Disconnect 전용 큐로 전달한다. 담당 Zone 워커의 `ZoneEventHandler`가 상태를 꺼내 `CacheCommandSender → IMessageQueue → Cache InMemory`로 저장을 요청한다. 로비 캐릭터는 `SessionLifecycleHandler`에서 같은 저장 요청 경로를 사용한다.
- Disconnect 전용 큐를 따로 두는 이유: 이벤트 큐에서 거절되면 세션에 이미 `disconnectQueued`가 찍혀 있어 다시 시도할 수 없고, 캐릭터는 종료 때까지 저장되지 않는다. Disconnect는 세션마다 한 번만 생기므로 `MAX_USER_CAPACITY` 이상 크기의 전용 큐는 정상 운영에서 넘치지 않는다. 재시도 목록은 두지 않는다.
- Zone 워커는 틱마다 일반 이벤트를 먼저 처리하고, 그 뒤에 Disconnect 전용 큐를 모두 비운다.
- Zone을 이동하는 중에 접속이 끊겨도 캐릭터 상태는 한 번만 저장한다. 이동 중인 캐릭터의 상태는 도착 Zone이 입장을 처리할 때까지 세션의 pending transfer에 보관된다.
  - 접속 종료가 먼저 처리되면 `CompleteZoneDisconnect`가 pending transfer를 꺼내 저장하고 세션을 지운다. 뒤에 도착 Zone이 입장 이벤트를 처리할 때는 세션이 없으므로 아무것도 하지 않는다.
  - 입장이 먼저 끝나면 캐릭터는 이미 도착 Zone에 들어가 있으므로, 접속 종료 처리가 Zone에서 캐릭터를 꺼내 저장한다.

DBWorker와 CacheFlush는 BackPressure queue를 사용하지 않는다. Bounded `RingQueue`가 가득 차면 오류를 기록하고 호출부 상태를 복구한다. 자세한 worker 구성은 Work Queue Policy에 정리한다.

## 7. 검증

[NonBlockingBackPressureQueue 테스트](../../UnitTests/BaseLib/NonBlockingBackPressureQueue.cpp)

- degraded 전환과 복구
- Droppable drop과 Important defer
- `DurableOnOverflow`만 복구 로그 콜백 호출

[BlockingBackPressureQueue 테스트](../../UnitTests/BaseLib/BlockingBackPressureQueue.cpp)

- Droppable drop과 Important defer 우선 처리
- `DurableOnOverflow`만 복구 로그 콜백 호출
- Drain과 HardStop

[Zone 이벤트 큐 테스트](../../UnitTests/CoreLib/ZoneEventQueue.cpp)

- 이벤트 큐 포화 시 Transfer 거절, ProfileVersion defer
- Disconnect 전용 큐가 `MAX_USER_CAPACITY`개를 모두 받음

구현:

- [NonBlockingBackPressureQueue](../../BaseLib/Queue/Queue.NonBlockingBackPressure.ixx)
- [BlockingBackPressureQueue](../../BaseLib/Queue/Queue.BlockingBackPressure.ixx)

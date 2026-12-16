# Graceful Shutdown & 자원 정리 순서

## 1. 개요

**요약.** 서버 종료 시 입력 중단부터 DB 반영까지의 정리 순서와, ASan 부하 테스트에서 찾은 종료 버그와 자원 정리 규칙을 정리한다.  
**현재 상태.** 입력 중단 → 수락된 입력 정리 → 캐릭터 저장 요청 → Cache·DB 큐 처리 → 자원 해제 순서로 종료한다. 저장 등록 거절과 DB 쓰기 실패는 자동 재시도하지 않는다.  

> 메모리 안전성·누수 검증 수치는 [ASAN.md](../testing/ASAN.md)에 별도로 정리했다.

## 2. 배경

원래 종료 시 캐릭터 상태를 DB에 안전하게 저장하는 graceful shutdown 경로를 설계해 두었으나, 이후

- 로거를 전역(global) `unique_ptr`로 전환
- DB 워커(`DBWorker`)를 나중에 추가

하는 과정에서 종료 경로가 흐트러졌고, graceful shutdown이 잠시 방치된 상태가 되었다.
이후 ASan([ASAN.md](../testing/ASAN.md))으로 더미 클라이언트 2000명 부하 테스트를 돌리면서 종료 시 발생하던 크래시/데이터 유실을 하나씩 잡아 자원 정리 순서를 다시 정립했다.

## 3. 종료 파이프라인 (`MainServer/main.cpp`)

종료 처리는 **입력 중단 → 남은 입력 처리 → 내부 상태 저장 및 정리 (DB 쓰기 작업 생성) → DB 반영** 순서를 따른다.  
뒤 단계가 앞 단계의 결과에 의존하므로, 저장 작업을 넘기기 전에 그 작업을 받을 자원을 종료하지 않아야 한다.  
이 순서는 저장을 위한 전제이며, 큐 등록이나 DB 쓰기 실패의 복구까지 보장하는 것은 아니다.

이 순서의 근거는 파이프라인이 producer-consumer 체인이라는 데 있다 — net(입력 생산) → core(입력 소비·DB write 생산) → cache(DB write 소비).   
각 P-C 경계에서 **producer(상류)를 먼저 종료**해야, consumer(하류)가 "더 이상 새 입력이 없는" 상태에서 이미 받은 것만 drain하고 안전하게 끝낼 수 있다.  
순서가 뒤집히면 producer가 이미 멈춘 큐에 계속 작업을 넣어 유실되거나, 새 입력이 끊이지 않아 drain이 끝나지 않는다.  

> P-C 역전이 두 곳 있어 다음과 같이 종료 정책을 나눴다.
> - core → net (send): `net.StopProducers()`로 수신·Ping 생산을 먼저 멈추고, IOCP의 정리는 Core 종료 뒤 `net.FinishShutdown()`에서 처리한다.
> - cache → core (응답): consumer(core)가 producer(cache)보다 먼저 정리되지만, core 큐의 `m_running` 체크로 방어. 종료 중 도착하는 응답은 버려도 되므로(나가는 클라이언트 대상) 무해.

```cpp
// try 범위 내부: Shutdown::Run()의 호출 순서
net.StopProducers();   // 수신·Ping·네트워크 성능 집계 정지
auth.Stop();          // 인증 이벤트 루프 정지
core.StopProducers(); // NonSimulation drain → Zone 정지 → Broadcast·Chat·성능 집계 정지
core.FinishShutdown(); // Core 응답 큐 정지 → SessionManager의 남은 캐릭터 저장 요청
net.FinishShutdown();  // IOCP 정리
cache.Shutdown();     // 요청 큐 → DB 워커 → 최종 dirty flush → WAL 정리

// 위 종료 호출과 Initializer 등 지역 객체의 소멸은 try 범위 안에서 완료된다.
// 범위를 빠져나온 뒤 로거를 파괴하고, 그 다음 spdlog를 정지한다.
Core::sysLogger.reset();
Core::gameLogger.reset();
Core::errorLogger.reset();
Core::perfLogger.reset();
spdlog::shutdown();
```

### 단계별 목적

| 단계 | 호출 | 목적 |
|---|---|---|
| 1. 입력 중단 | `net.StopProducers()` → `auth.Stop()` | 수신·Ping과 인증 이벤트 루프의 생산을 멈춘다 |
| 2. 남은 입력 처리 | `core.StopProducers()` | NonSimulation 큐를 drain한 뒤 Zone 워커를 정지한다. Zone은 남은 Disconnect를 처리하고, 이어 Broadcast·Chat·성능 집계를 정지한다 |
| 3. 내부 상태 저장 | `core.FinishShutdown()` | Core 응답 큐를 정지하고, 로비에 남은 캐릭터(`lobbyZone.TakeCharacter()`)와 `sessionManager.Shutdown()`이 돌려준 이동 중 상태의 저장을 요청한다 |
| 4. DB 반영 | `cache.Shutdown()` | 요청 큐와 DB 워커를 drain한 뒤, DB 콜백이 바꾼 상태까지 최종 dirty flush에 반영하고 WAL을 정리한다 |

### 캐릭터 상태 저장 프로세스 

캐릭터 상태는 메모리에만 존재하는 휘발성 상태라 종료 시 반드시 DB로 내려야 한다.  
3단계에서 저장 메시지를 만들고, 4단계에서 접수된 작업의 DB 쓰기를 수행한다.  
각 큐/워커의 drain은 접수된 작업을 처리하고 종료하기 위한 것이며, DB 쓰기 성공을 뜻하지는 않는다.

```
[3. 내부 상태 저장]  lobbyZone.TakeCharacter(), sessionManager.Shutdown()  (core.FinishShutdown)
                       → cache recvMQ.EnqueueMessage()  (이 시점 cache 살아있음)
[4. DB 반영]         cache recvMQ.Stop() → drain        (cache.Shutdown)
                       → MessageDispatcher::Process() → CharacterHandler::SaveState()
                         → dbWorkerGame.Enqueue()       (DB write 작업)
                     dbWorkerGame.Stop() → drain         → 실제 DB write 후 종료
```

- 순서 보장: 저장 메시지를 넣는 시점(3단계)엔 cache가 살아있고, 소비(4단계)는 그 뒤에 온다.  
- 접수된 작업 처리: cache recvMQ·dbWorker 모두 Stop 시 큐를 drain하고, `Stop()`의 `join()`이 drain 완료까지 블록한다.

### 저장 실패와 재시작 복구의 범위

필드의 Disconnect는 Zone의 Disconnect 전용 큐에 등록한다. Zone 워커는 세션과 `ownershipEpoch`를 확인하고 캐릭터를 이탈시킨 뒤 `CacheCommandSender`로 저장을 요청한다. 이동 중인 세션은 `ZoneTransfer`에 보관한 캐릭터 상태를 저장한다.

로비 접속 종료와 서버 종료 시 남은 캐릭터도 `SessionManager → CacheCommandSender → Cache InMemoryQueue → MessageDispatcher → CharacterHandler::SaveState → DBWorker` 경로로 저장을 요청한다.
현재 [CharacterHandler::SaveState](../../CacheLib/Handler/CharacterHandler.cpp)는 DB 작업의 접수 결과를 검사해 거절 시 오류 로그를 남긴다. DB 갱신이 실패 결과를 반환하면 작업 내부에서 로그를 남기지만 실패 콜백은 지정하지 않으며, 자동 재시도는 없다.
인벤토리·골드 캐시의 dirty 복원과 flush 재시도는 별도 경로이므로 캐릭터 상태 저장에 적용되지 않는다.

Cache InMemoryQueue의 `DurableOnOverflow` 메시지(캐릭터 상태 저장, 골드 입금)는 큐에 넣을 수 없으면 [DurableLogger](../../CoreLib/Cache/DurableLogger.cpp)에 기록한다. 큐가 멈춘 뒤 늦게 온 요청도 같다. 기록은 append 성공 기준이고, 디스크 flush는 최대 20ms 늦다.  
정상 종료 시 로거는 워커가 마지막 flush를 시도하고 끝날 때까지 기다린 뒤 WAL을 닫는다. 

따라서 정상 종료 순서, 실행 중 재시도, 재시작 복구는 구분해야 한다. 인벤토리의 재시작 복구는 별도의 [WALManager](../../CacheLib/Persistence/Persistence.WAL.ixx)가 담당한다.

### Queue 종료 정책

- **전체 drain**은 NonSimulation에서 수락한 Work·Disconnect·LobbyReturn, Cache recvMQ, CacheFlush `flushQ`, DBWorker 큐에 적용한다.
- **Zone 종료**는 틱 루프를 멈춘 뒤 Disconnect 전용 큐를 처리한다. 기본 큐와 지연 큐의 다른 이벤트는 해제한다.
- **HardStop**은 Core recvMQ, Broadcast, Chat 큐에 적용한다.


## 4. 종료 시 발견·수정한 문제들

ASan 부하 테스트를 돌리며 발견한 종료 관련 문제들. 아래 사례는 당시 코드에서 발생했으며, 이름은 현재 코드 기준으로 적었다(`CleanUp1`·`CleanUp2` → `StopProducers()`·`FinishShutdown()`, `ZoneThreadSet` → `ZoneEventRouter`, `StateManager` → `SessionManager`·`ZoneEventRouter`). 검출 수단은 ASan(메모리 오류)과 종료 로그 관찰이 섞여 있어 각 항목에 표시했다.

### 1. `Stop()` 이중 호출 + 로거 파괴 후 접근  — *ASan: access-violation*

`~Initializer()`가 `StopProducers()`/`FinishShutdown()`을 호출하는데, main에서 이미 명시적으로 CleanUp을 부른 뒤라 **Stop이 두 번 실행**됐다. 
두 번째 호출은 `spdlog::shutdown()`·`sysLogger.reset()` 이후(스코프 종료 시 소멸자)라 이미 파괴된 전역 로거를 역참조 → access-violation.  

- 증상: `ZoneEventRouter::Stop`/`CorePerfCollector::Stop`에서 `ILogger::LogInfo` 널 역참조  
- 조치: Stop의 중복 호출을 막고 종료 순서를 정리했다. 현재 main은 정상 종료와 예외 해제 모두 `Shutdown`으로 같은 정지 순서를 적용하고, Initializer 등 지역 객체가 소멸한 뒤 전역 로거를 해제한다.

```cpp
void Stop() {
    if (!m_running.exchange(false, std::memory_order_relaxed))
        return;                 // 이미 정지됨 → 재호출 무시
    // ... join ...
    sysLogger->LogInfo(...);    // 지역 객체 정리가 끝날 때까지 로거를 유지
}
```

### 2. 소멸 순서로 인한 UAF (`Net::Initializer`) — *ASan: heap-use-after-free*

멤버는 **선언의 역순으로 소멸**한다. `overlappedExPool`이 `packetPool`/`bigPacketPool`보다 먼저 선언돼 있어 패킷 풀이 먼저 파괴되었다. 그 뒤 overlappedExPool이 소멸하면서 가지고 있던 in-flight 패킷을 이미 파괴된 풀에 반납하려다 Use-After-Free가 발생했다.

- 의존 관계: `X`가 `Y`의 자원을 보유하면 `Y`가 `X`보다 나중에 소멸해야 함 (= 먼저 선언)
  - `overlappedExPool`(STOverlappedEx) → 패킷 보유(스마트 포인터)
  - `clientContextPool`(ClientContext) → overlappedExPool의 overlapped 보유 (Send Queue)
- 필요한 선언 순서: packetPool, bigPacketPool → overlappedExPool → clientContextPool
- 조치: 두 패킷 풀을 `overlappedExPool` 앞으로 이동

### 3. 로거 파괴 시 `spdlog` async flush 에러 — *spdlog 에러 로그*

"async flush: thread pool doesn't exist anymore" 에러의 근본 원인은 **`External::Logger::~Logger()`가 인스턴스마다 `spdlog::shutdown()`을 호출**한 것.  
로거 4개(sys/game/error/perf)가 하나의 전역 스레드풀을 공유하는데, 첫 로거가 파괴되며 풀을 내려버리면 나머지 로거의 flush가 죽은 풀을 참조한다.  
(에러가 [system]↔[game]으로 옮겨다닌 것도 "두 번째로 파괴되는 로거"가 바뀌었기 때문.)

- 조치 1: `~Logger()`에서 `spdlog::shutdown()` 제거 — 소멸자는 자기 로거만 flush.  
- 조치 2: 전역 풀 종료는 main에서 모든 로거 reset 후 한 번만 호출. 또한 로거 reset을 `spdlog::shutdown()`보다 먼저 두어 async 로거가 살아있는 풀로 flush하도록 함.  

### 4. DB 워커가 종료 시 큐를 버려 캐릭터 저장 유실 — *에러 로그*

`DBWorker::ThreadFunc`가 `m_running`을 false로 보면 큐에 작업이 남아도 즉시 break → 종료 시점에 enqueue된 캐릭터 상태 DB write가 **처리 전에 폐기**됐다. (ASan이 아니라 종료 시 남은 error log로 발견)  
- 조치: 큐가 비고 running=false일 때만 종료하도록 변경 → 남은 작업 전부 처리 후 exit

```cpp
while (true) {
    std::function<void(T*)> work;
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_cv.wait(lock, [this]{ return !m_queue.empty() || !m_running.load(); });
        if (m_queue.empty()) break;   // running=false로 깨어났고 큐도 비었음 → drain 완료
        work = std::move(m_queue.front());
        m_queue.pop();
    }
    // process(work)
}
```

`Stop()`이 `join()`으로 블록하므로 main 스레드는 워커의 drain 완료를 기다린다.
running=false 이후엔 producer(recvMQ, dispatcher)가 먼저 멈춰 새 작업이 안 들어오므로
큐는 단조 감소 → 반드시 비게 되어 종료가 보장된다.

> 현재 `DBWorker::Enqueue`는 락 안에서 `m_running`과 큐 접수 성공 여부를 검사한다. 정지 상태이거나 큐가 가득 차면 로그를 남기고 `DBEnqueueResult::Rejected`를 반환한다.

## 5. 종료 처리에서 지킨 것

- Stop/CleanUp은 `running.exchange(false)`나 `joinable()` 검사로 반복 정지를 안전하게 처리한다.
- 정상·예외 종료 모두 지역 객체의 정지·소멸을 먼저 완료하고 전역 로거를 reset한다. 소멸자에서 로그를 남길 때도 로거가 살아있도록 수명을 정한다.
- 로거는 spdlog 스레드풀보다 먼저 파괴한다. async 로거가 살아있는 풀로 flush해야 하기 때문이다.
- 자원을 제공하는 풀을 먼저 선언하고, 그 자원을 보유하는 쪽(소비자)을 나중에 선언한다. 멤버는 선언 역순으로 소멸하므로 소비자가 먼저 소멸해 살아있는 풀에 자원을 반납할 수 있다. 순서를 바꿀 때는 이 의존 관계를 주석으로 남긴다.
- main이 소유한 게임 데이터는 부팅 시 한 번 로드된다. Core와 Cache는 읽기 전용 참조를 쓰며, 두 Initializer가 소멸한 뒤 게임 데이터가 해제된다.
- main은 Net → Cache → Core 순서로 Initializer를 생성한다. Core는 생성자에서 Net·Cache·SessionAuth의 인터페이스를 받는다. Net과 Cache는 Core가 생성된 뒤 중계 객체에 Core 인터페이스를 연결하고 준비 상태를 확인한다. 명시적 정지는 `Shutdown::Run()`의 순서를 따르며, 소멸은 Core → Cache → Net 순서로 진행된다. Core는 소멸자에서 종료 함수를 다시 호출하므로 Net과 Cache가 그때까지 살아 있어야 한다.
- 종료 순서는 producer-consumer 관계로 결정된다. drain 대상으로 정한 파이프라인(net → core → cache, 그리고 내부의 recvMQ → dbWorker)에서는 상류를 먼저 멈춰 새 입력을 끊고, 하류가 남은 것을 drain한 뒤 종료한다. 뒤집히면 유실이나 무한 대기가 된다.
- 큐·워커마다 hard stop(남은 것 버림)인지 graceful drain(비울 때까지 처리)인지 명시한다. DB write처럼 유실이 곧 데이터 손실인 경로는 반드시 drain이다.

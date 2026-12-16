# MMORPG 서버 설계 결정

현재 서버 구조의 선택 근거와 보장 범위를 정리했다. 변경 전후 사례는 서버 리팩터링 문서에 따로 남겼다.

## 0. 출발점

- 한 유저의 시야에 수백 명이 들어올 수 있는 작은 맵을 가정했다.
- 지속되는 월드를 Zone으로 나눠 공간 내 상호작용을 처리하고 아이템·재화 상태를 보존한다.

## 1. 상태 전파

### 1.1 Cell 단위 직렬화

객체별 리플리케이션은 수신자마다 관심 영역과 baseline을 관리해 보낼 상태를 조립한다.  
여기서는 같은 Cell을 보는 유저에게 같은 상태를 보내므로, Cell당 한 번 만든 Chunk를 여러 세션이 공유하도록 했다.  
수신자별 조립을 줄이는 대신 커넥션별 baseline과 필드 맞춤 전송은 두지 않았다.  

서버는 관찰자별 AOI 개체 목록을 비교하지 않는다. 관찰자가 Cell을 옮기면 새로 보이는 대상은 다음 Full Snapshot에서 생성되고, 5초마다 보내는 Full Snapshot이 누락을 보정한다.

### 1.2 밀집도와 전송량

직렬화 결과를 공유해도 실제 송신량은 수신자 수만큼 늘어난다.  
맵과 시야가 고정된 상태에서 밀집도가 높아지면 관측 대상과 수신자가 함께 늘어 전송량이 제곱에 가까워질 수 있다.  
주변 최대 9개 Cell로 전파 대상을 제한하고, Delta로 변경 필드만 보내며, 여러 Cell의 Chunk를 묶어서 송신한다.  
→ [Snapshot](Snapshot.md), [AOI](../refactoring/AOI.md), [송신 파이프라인](IOCPSendPipeline.md)  

## 2. 시뮬레이션과 스레드 경계

### 2.1 Zone별 틱

같은 공간의 이동·전투·몬스터 갱신을 함께 처리하도록 Zone마다 전용 틱 스레드를 뒀다.  
IOCP 워커가 받은 시뮬레이션 패킷과 Zone 요청은 `ZoneEvent`로 전달하고, Zone 워커가 틱 사이에 처리한다.  
아이템 사용·장비 변경과 종료 시 캐릭터 저장도 담당 워커에서 수행해 `ZoneState`의 mutex를 제거했다.  
세션 소속은 `SessionManager`의 샤드 잠금으로 보호한다.

### 2.2 20Hz와 되감기

한 틱에 많은 엔티티를 처리할 수 있도록 50ms의 예산을 잡았다.  
현재 Unity 클라이언트는 내 캐릭터의 예측·보정과 원격 엔티티의 좌표 표본 보간으로 화면을 보완한다.  
FPS의 히트스캔은 쏜 순간에 보였던 위치가 중요하지만, 이 서버의 전투는 스킬 범위·시전 단계·지속시간에 걸쳐 판정한다.  
보스 스킬도 여러 Phase에서 반복 판정하므로, 과거 좌표로 되감기보다 현재 틱의 월드 상태를 기준으로 처리했다.  
현재 로직과 캐릭터 Delta 전파는 모두 20Hz다. 판정 해상도를 높여야 한다면 로직 틱과 전파 주기를 분리할 수 있다.  
→ [Tick](Tick.md)

2,000명 벤치마크에서는 평균 0.399~1.010ms, p99 최대 6.346ms로 50ms 예산에 여유가 있었다.  
관측 최대는 42.750ms였고, 50ms를 넘긴 틱은 없었다.  
CPU 자원 사용은 따로 측정하지 않았으며, 실제 송신과 여러 Zone의 동시 실행도 측정에서 빠져 있다.  
→ [Zone Tick 벤치마크](../testing/Benchmark_ZoneTick.md)  

### 2.3 엔티티별 Actor 대신 Zone

광역 스킬 하나도 시전자·여러 대상·활성 스킬·주변 Cell의 상태를 함께 보고 갱신해야 한다.  
엔티티마다 독립된 Actor로 나누면 같은 틱의 상태를 모으고 판정 결과를 반영하는 순서를 별도로 조정해야 한다.  
자주 참조하는 상태를 Zone에 모아 한 실행 흐름에서 갱신하는 쪽을 택했다.  
Actor를 적용하더라도 이 상태 공유 범위에는 엔티티 하나보다 Zone이나 독립된 던전 인스턴스가 맞는다.  

### 2.4 작업 큐와 Triple Buffer

- **Zone 이벤트 큐.** BackPressure 큐를 사용한다. 기본 큐가 차면 일반 이벤트와 Zone 이동 요청을 거절하고, 이동 요청이 거절되면 출발 Zone의 상태를 유지한다. 접속 종료는 전용 큐로 받는다.
- **Broadcast 큐.** 같은 Zone의 작업은 같은 워커 큐로 보내 송신 순서를 지킨다. 대기 작업 한도를 넘으면 송신 작업을 버리므로, 버린 Delta에만 담긴 변경은 누락될 수 있다.
- **초기 계획과 변경.** 처음에는 패킷에 seq를 붙여 클라이언트가 순서를 맞출 계획이었다. seq를 넣으면 Delta 패킷이 커지고 클라이언트 처리도 늘어, Zone을 고정 워커에 배정해 서버에서 순서를 지키는 더 단순한 방식으로 바꿨다. [초기 부하 테스트와 변경 과정](../testing/DummyTest.md)
- **전송 대상.** Zone 워커가 Cell별 세션 ID 목록을 Triple Buffer로 발행하고, Broadcast 워커는 `SessionManager`나 `ZoneState`를 조회하지 않고 이 목록을 읽는다.

→ [작업 큐](WorkQueue.md), [Triple Buffer](TripleBuffer.md), [WorkerQueue 벤치마크](../testing/Benchmark_WorkerQueue.md)  

### 2.5 채팅 워커

채팅은 Zone과 별도의 워커에서 처리하며, 월드·Zone 채팅을 대상별로 묶어 보낸다. 큐가 차면 일반 채팅은 버린다.  
→ [작업 큐](WorkQueue.md)

### 2.6 DB 작업

- **DB 워커.** Handler가 DB I/O를 DB 워커로 넘겨, 느린 I/O가 요청 처리 스레드를 붙잡지 않게 한다.
- **캐시 미스.** `DB_READING` 상태로 같은 키의 중복 조회를 막는다.

→ [작업 큐](WorkQueue.md), [캐시 설계](CacheLib.md)

### 2.7 컴포넌트 연결

- 각 라이브러리의 Initializer는 내부 컴포넌트를 만들고 생성자로 의존성을 전달한다. 서버 시작 지점에서 라이브러리 간 의존성을 연결한다. 생성·중계 객체 연결·시작 순서는 [서버 시작과 종료](GracefulShutdown.md)에 정리했다.
- `PacketDispatcher`는 `IZonePacketQueue`·`INonSimulationQueue`로 요청을 보내고, `ISessionStatusReader`로 세션 상태를 읽는다. 역할별 인터페이스는 사용하는 기능의 범위에 맞췄다.
- 스레드를 넘는 작업은 생산자 → 큐 → 소비자 → 반납 지점을 따라간다.

ZoneState 내부는 입퇴장·전환, 게임 상태 갱신, 스냅샷 전파로 나눈다. 하위 객체는 필요한 데이터·형제 객체만 참조하며 ZoneState를 역참조하지 않는다. 현재 연결은 순환 없이 구성된다.

![이미지 로드 실패](../../images/Architecture_ZoneState.png)

[ZoneState Facade 적용 과정](../refactoring/ServerRefactoring.md)

### 2.8 Zone 이동과 초기 상태 전송

- **비동기 이동.** 출발 Zone은 세션에 이동 대기 정보를 등록하고 도착 Zone에 이벤트를 보낸다. 도착 Zone의 수락·거절도 이벤트로 처리하며 다른 Zone 워커를 동기 대기하지 않는다.
- **실패 복구.** 도착 이벤트 접수에 실패하면 출발 상태를 유지한다. 도착 후 진입에 실패하면 출발 Zone으로 복귀를 요청하고, 복귀를 접수하거나 처리할 수 없으면 로비 반환 경로를 사용한다.
- **소속 확정.** `SessionManager`가 이동 대기 정보와 epoch를 확인해 새 소속을 확정한다. 처리 중 접속 종료로 확정이 거절되면 도착 Zone에 임시 등록한 캐릭터를 제거한다.
- **ACK와 bootstrap.** `ServerResponseWorker`가 Zone 변경 ACK를 네트워크 계층에 넘긴 뒤 담당 Zone에 bootstrap을 요청한다. Zone에서 캡처한 bootstrap과 이후 Full·Delta는 같은 Broadcast 워커 큐로 보낸다. 이는 서버의 송신 요청 순서이며 클라이언트 수신 완료를 기다리는 절차는 아니다.

## 3. TCP와 종료 처리

### 3.1 TCP와 Delta Snapshot

위치는 다음 갱신으로 대체할 수 있지만 거래·인벤토리 요청은 전달과 처리 순서가 중요하다.  
이 서버는 두 종류를 하나의 연결로 처리하고, 전투도 순간 조준보다 범위·지속시간·스킬 단계에 비중을 두므로 TCP를 선택했다.  
상태를 매번 전부 보내지 않고 Delta·AOI로 전송량을 줄여 송신이 밀리는 부담을 낮췄다.  
패킷이 유실되면 재전송을 기다리는 동안 뒤의 데이터도 지연된다.  
스트림은 수신 버퍼에서 패킷으로 재조립하고, 응답 없는 세션은 Ping으로 탐지한다.  
→ [Snapshot](Snapshot.md), [ClientContext](ClientContext.md), [Ping](PingLoop.md)  

### 3.2 종료 순서

- **종료 순서.** 입력 중단 → 수락된 입력 정리 → 캐릭터 상태 저장 요청 등록 → Cache·DB 큐 처리 → 자원 해제.
- **실패 처리.** 위치·스탯 저장의 등록 거절과 DB 쓰기 실패는 자동 재시도하지 않는다. Cache 큐 포화 시 남기는 durable fallback 로그는 자동 재처리하지 않는다. 인벤토리 WAL은 별도 경로에서 재시작 시 복구한다.

→ [Graceful Shutdown](GracefulShutdown.md)  

### 3.3 소켓과 세션, 수신 버퍼

- **연결 종료.** Ping 응답이 끊기면 IOCP에 소켓 종료를 요청한다.
- **세션 조회.** `SessionManager`가 소켓과 세션 ID 양방향 조회를 제공한다. 조회에 쓰는 샤드 잠금은 송수신 제출과 공유하지 않는다.
- **소켓 수명.** 소켓 핸들과 송수신 제출, 닫기는 세션별 `SessionSocket`이 맡는다. 세션 ID가 맞을 때만 제출하므로, 닫힌 소켓의 핸들 값을 OS가 새 연결에 재사용해도 이전 세션의 I/O가 섞이지 않는다.
- **버퍼 수명.** `ClientContext`는 패킷 참조와 미완료 수신 I/O가 모두 끝난 뒤에만 재사용한다.

[Ping 처리](PingLoop.md) · [ClientContext](ClientContext.md) · [세션 데드락 디버깅](../testing/SessionManagerDeadLock.md)

## 4. 고정 객체풀

이전 부하 테스트에서 I/O 병목과 풀 고갈이 함께 나타났다.  
그 순간 추가 할당까지 수행하지 않도록 패킷·Overlapped·Message 풀을 고정 크기로 바꿨다.  
예상 수요를 넘으면 할당이 실패하므로, 버려도 되는 작업은 drop하고 저장 작업은 해당 경로의 재시도·실패 정책을 따른다.  
→ [ObjectPool](../refactoring/ObjectPool.md), [Back Pressure](BackPressure.md)  

## 5. 영속 데이터와 장애 복구

### 5.1 Write-Back과 WAL

잦은 인벤토리·골드 변경을 모아서 DB에 쓰기 위해 Write-Back 캐시를 사용했다.  
인벤토리는 변경 이미지를 WAL에 남겨 재기동 시 DB 미반영분을 복원한다.  
fsync는 응답 전에 기다리지 않고 비동기로 수행하므로, 아직 디스크에 동기화되지 않은 마지막 로그는 유실될 수 있다.  
골드는 일부 유실을 허용하고 DB Write-Back에 의존하는 정책으로, WAL을 적용하지 않는다.  
장기 DB 장애 시 dirty 데이터 총량 제한은 남은 작업이다.

### 5.2 거래소 배송과 등록

구매·취소한 아이템은 Outbox로 재배송하고, 인벤토리 blob에 함께 저장한 Inbox로 중복 지급을 막는다.  
등록은 아이템 차감 후 매물을 만든다. 그 사이에 서버가 죽으면 보상할 기록이 없어 아이템이 유실될 수 있다.  
→ [캐시](CacheLib.md), [WAL](WAL.md), [거래소](Bazaar.md), [복구 테스트](../testing/CacheDurabilityTest.md), [거래소 테스트](../testing/BazaarTest.md)  

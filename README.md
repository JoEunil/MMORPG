# C++ MMORPG 서버

C++20과 Windows IOCP로 만든 개인 프로젝트다. 이동, 스킬, 몬스터, 인벤토리, 거래소, 채팅을 구현했다.  
클라이언트의 요청을 서버에서 판정하는 Server Authoritative 구조로, 여러 사용자가 같은 월드 상태를 공유하는 MMORPG 서버를 만드는 것이 목표다.  
수천 명의 동시 접속과 한 유저의 시야에 수백 명이 들어오는 조건을 전제로, 상태 전파 비용·스레드 간 작업 전달·DB 저장 전 장애 복구를 중심으로 설계했다.  

[포트폴리오 PPT](https://docs.google.com/presentation/d/1Sz7WlzlE4qYqyXO43ad0i0CYAFvzJMR2/edit?usp=sharing&ouid=104250523129405797740&rtpof=true&sd=true) · [2,000명 접속 시연 영상](https://youtu.be/2q2kZwI3uSQ) · [빌드 및 실행](BUILD.md)

[서버 설계 결정](docs/server/design/DesignDecisions.md) · [서버 리팩터링](docs/server/refactoring/ServerRefactoring.md) · [CodeExplorer](https://joeunil.github.io/MMORPG/reports/server-project-map.html)

## 핵심 설계 및 검증 결과

- **부하 테스트**: 단일 PC Loopback 환경에서 5,000명 규모 부하 테스트 수행 및 동작 검증
- **상태 전파**: Cell 기반 AOI, Full/Delta Snapshot 및 패킷 Chunk 공유
- **동시성 제어**: Zone 상태의 단일 스레드 소유 및 작업 특성별 Queue 정책 적용
- **장애 복구**: WAL 및 Outbox/Inbox 적용, 크래시 주입 테스트 수행
- **성능 검증**: 작업 큐·Triple Buffer·WAL의 정책별 벤치마크 수행

## 구조

![라이브러리 책임 및 의존 관계](images/Architecture_Server.png)

GameServer는 단일 프로세스로 실행한다. NetLibrary는 네트워크와 세션, CoreLib는 게임 로직, CacheLib는 캐시와 DB I/O를 담당한다. 공통 자료구조와 풀은 BaseLib, 로그와 세션 인증은 ExternalLib에 둔다. 로그인 서버는 Node.js, DB는 MySQL, 세션 저장소는 Redis를 사용한다.

컴포넌트 생성과 의존성 주입은 서버 시작 지점과 각 라이브러리의 `Initializer`에 모았다.

### NetLibrary — 네트워크와 세션

IOCP가 받은 데이터를 세션별 `ClientContext`에서 누적하고, `NetPacketFilter`를 거쳐 Core로 전달한다. Core의 송신 요청은 `INetworkSender`로 받고, 세션별 송신 순서와 버퍼 수명을 관리한다.

![이미지 로드 실패](images/Architecture_NetLib.png)

### CoreLib — 게임 상태와 요청 처리

`PacketDispatcher`가 요청을 Zone과 NonSimulation 처리 경로로 나눈다. `ZoneEventRouter`가 Zone별 상태와 워커를 소유한다. `ZoneThread`가 `ZoneTickRunner`로 틱을 실행하고, `ZoneHandler`가 이벤트를 처리해 `ZoneState`를 갱신한다. `SessionManager`는 세션과 Zone 소속을 관리하며, 채팅과 스냅샷 전송은 별도 워커가 맡는다.

![이미지 로드 실패](images/Architecture_CoreLib.png)

### CacheLib — 캐시와 DB 저장

`MessageDispatcher`가 요청을 기능별 Handler로 나누고, Handler와 저장소가 조회·변경을 처리한다. DB 작업은 `DBWorker`에 넘긴다. 인벤토리·골드의 변경 항목은 `CacheFlush`가 별도 워커에서 모아 저장한다. 인벤토리는 WAL로 DB 저장 전 장애에 대비한다.

![이미지 로드 실패](images/Architecture_CacheLib.png)

## CodeExplorer — 코드 구조 탐색기

AI Agent를 활용해 만든 Clang 기반 C++ 코드 탐색 도구다. 서버 구조를 파악하고 리팩터링할 부분을 찾기 위해, 관심 클래스·메서드만 골라 관계와 코드 위치를 확인하도록 만들었다.

[CodeExplorer — 코드 구조 탐색기 열기](https://joeunil.github.io/MMORPG/reports/server-project-map.html) · [사용 안내](Resources/CodeExplorer/README.md) · [도구를 활용한 실제 리팩터링 사례](docs/server/refactoring/CodeExplorerRefactoring.md)

<a href="https://joeunil.github.io/MMORPG/reports/server-project-map.html">
  <img src="Resources/CodeExplorer/Screenshots/selected-core-classes.png" alt="관심 클래스만 선택해 연결 관계를 확인한 CodeExplorer 예시 — 클릭하면 보고서로 이동" width="760">
</a>

- **구조 탐색**: 클래스 지도·메서드 지도·클래스 내부 멤버 지도에서 필요한 관계를 좁혀 본다.
- **변경 후보 검토**: 순환 의존과 리팩터링·성능 개선 후보에서 관련 코드와 연결 근거를 확인한다.

활용 사례에는 도구 제작 → 후보 발견 → 개발자 판단 → 실제 구조 개선으로 이어진 과정을 정리했다.

## AI 활용과 클라이언트 개발

실제 게임 화면과 개발 과정은 [AI AGENT 클라이언트 개발 작업](https://joeunil.github.io/MMORPG/)에 정리했다.

<a href="https://joeunil.github.io/MMORPG/">
  <img src="site/media/ai-agent-preview.png" alt="AI Agent Unity 클라이언트 실제 사냥 화면 — 클릭하면 작업 사이트로 이동" width="640">
</a>

- 서버의 설계 검토·코드 리뷰·일부 테스트 작성·리팩터링에 AI를 활용한다. [AI 활용](docs/ai/AI-REFLECTION.md)
- 인벤토리·거래소 UI를 포함한 Unity 개발에 멀티 에이전트를 활용한다. [멀티 에이전트 클라이언트 개발](docs/ai/AI-AGENT.md)
- 『핸즈온 LLM』을 읽고 모델의 구조와 활용법을 정리했다. [생성형 LLM 학습 정리](docs/ai/LLM.md)

## 주요 설계

각 선택의 근거와 대안, 현재 보장 범위는 [서버 설계 결정](docs/server/design/DesignDecisions.md)에 정리했다.

- **Cell 단위 스냅샷.** Cell별로 한 번 만든 Chunk를 그 Cell을 보는 세션들이 공유하고, 주변 3×3 Cell에만 변경 필드를 Delta로 보낸다. 누락된 상태는 1초 주기 Full Snapshot으로 맞춘다. → [상태 전파](docs/server/design/DesignDecisions.md#1-상태-전파) · [Snapshot](docs/server/design/Snapshot.md)
- **Zone 스레드와 작업 전달.** 같은 공간의 이동·스킬·몬스터 갱신을 Zone 워커 하나가 처리하고, 다른 스레드의 요청은 Zone 이벤트 큐로 넘긴다. 송신은 별도 Broadcast 워커가 Triple Buffer로 전송 대상을 읽어 처리한다. → [스레드 경계](docs/server/design/DesignDecisions.md#2-시뮬레이션과-스레드-경계) · [작업 큐](docs/server/design/WorkQueue.md) · [Triple Buffer](docs/server/design/TripleBuffer.md)
- **Write-Back 캐시와 복구.** 인벤토리·골드를 메모리에서 바꾼 뒤 모아서 DB에 쓰고, 인벤토리는 WAL로, 거래소 배송은 Outbox/Inbox로 장애에 대비한다. fsync 전 tail과 거래소 등록 중 크래시는 유실될 수 있다. → [영속 데이터와 장애 복구](docs/server/design/DesignDecisions.md#5-영속-데이터와-장애-복구) · [WAL](docs/server/design/WAL.md) · [거래소](docs/server/design/Bazaar.md)

## 서버 리팩터링

중복 처리와 클래스 책임, 의존성 경계를 점검하며 서버를 정리했다. [서버 리팩터링](docs/server/refactoring/ServerRefactoring.md)에 변경 전후, 디자인 패턴 적용 사례, 판단 기준을 모았다.

- StateManager의 세션 관리와 Zone 작업을 `SessionManager`와 `ZoneEventRouter`로 나눴다.
- 호출부가 필요한 기능을 인터페이스로 분리하고, 메시지·패킷 구성의 공통 처리를 모았다.
- CodeExplorer로 관계를 좁혀 보며 순환 의존과 책임 분리 후보를 확인했다. → [활용 사례](docs/server/refactoring/CodeExplorerRefactoring.md)

## 테스트

자료구조의 경계 조건과 동시 접근, DB 연동, 서버를 강제 종료한 뒤의 복구를 나눠 테스트했다.  

| 검증 방식 | 확인한 내용과 기록 |
|---|---|
| 단위 테스트 (Google Test) | 큐·버퍼·객체풀의 경계 조건과 동시 접근, 큐 포화·종료 처리, WAL 손상 복구를 확인했다. [자료구조·캐시·WAL 단위 테스트 코드](UnitTests) |
| 마이크로 벤치마크 (Google Benchmark) | [작업 큐의 대기 방식·용량별 처리량 비교](docs/server/testing/Benchmark_WorkerQueue.md), [Triple Buffer의 spin 제한·yield 적용 비교](docs/server/testing/Benchmark_TripleBuffer.md), [WAL의 fsync 주기·writer 수별 처리량 비교](docs/server/testing/Benchmark_WAL.md)를 통해 정책을 검토했다 |
| 크래시 주입 | [DB 저장 전 WAL 복구](docs/server/testing/CacheDurabilityTest.md), [아이템 배송 반영 후·DB 저장 후 복구](docs/server/testing/BazaarTest.md#42-crash-상황-테스트-test-6--exactly-once-배송-검증)를 확인했다. 지정한 지점에서 프로세스를 강제 종료하고, 재기동 후 아이템 수량과 중복 지급 여부를 검사했다 |
| 통합 테스트 | 실제 DB를 연결해 [캐시 조회·변경·flush·LRU 퇴출](docs/server/testing/CacheLib_Test.md), [거래소 구매·배송·정산과 동시 구매 경합](docs/server/testing/BazaarTest.md)을 검증했다 |

### 부하 테스트와 메모리 검사

| 테스트 | 결과와 조건 |
|---|---|
| [5,000명 접속 부하와 송신 큐·연결 종료 문제 분석](docs/server/testing/DummyTest3.md) | i5-14400F, 게임 Zone 4개. 서버·DB·더미·모니터링을 같은 PC에서 실행한 loopback 시험이다. 접속·동작은 확인했지만 더미의 목표 액션 20Hz는 완전히 유지하지 못했다 |
| [2,000명 밀집도·이동량별 Zone 틱 처리 시간 측정](docs/server/testing/Benchmark_ZoneTick.md) | 2,000명, 분산/밀집과 이동량을 바꾼 8조건에서 각각 1,200틱 측정. 50ms 초과는 없었다. 입력 대기·실제 네트워크 전송·여러 Zone 동시 실행은 제외했다 |
| [ASan 부하·종료·단위 테스트의 메모리 오류 검사](docs/server/testing/ASAN.md) | 당시 2,000명 부하 시험과 단위 테스트에서 메모리 오류가 보고되지 않았다 |

- **CPU 프로파일링**: 5,000명 더미테스트 환경에서 CPU 사용 비용을 분석했으며, 월드 스냅샷 전파의 `WSASend` 경로에 비용이 집중됐다. [측정 결과와 호출 경로](docs/server/testing/DummyTest3.md#44-cpu-프로파일링)

## 트러블슈팅 기록

1. 기대 동작과 실제 동작을 비교해 재현 조건을 찾는다.
2. 생산 스레드 → 큐·버퍼 → 소비·반납 경로를 따라 원인을 좁힌다. 근거가 부족하면 로그, 호출 스택, 스레드 상태를 확인한다.
3. 수정 후 같은 조건에서 재현 여부와 관련 경계 조건을 확인한다.

- [SessionManager 데드락](docs/server/troubleshooting/SessionManagerDeadLock.md): SpinLock을 잡은 상태에서 같은 락을 다시 잡는 호출이 있었다. Context를 조회한 뒤 내부 작업은 NetHandler에서 처리하도록 옮겼다.
- [MPMC Queue 무한 대기](docs/server/troubleshooting/LockFreeQueueDebug.md): 스레드 상태와 호출 스택을 따라가며 pop 이후 슬롯 sequence를 잘못 갱신한 부분을 찾았다.
- [메모리 가시성 오류](docs/server/troubleshooting/MemoryOrderDebug.md): 두 atomic을 교차 확인하는 코드에서 acquire/release만으로는 필요한 순서를 보장하지 못했다. seq_cst로 수정했다.

## 앞으로 할 일

- DB 장애가 길어질 때 dirty 데이터가 계속 쌓이지 않도록 제한한다.
- 더미 클라이언트를 다른 PC로 분리해 action/s, 지연 분포, drop, 연결 종료를 함께 측정한다.

## 실행 및 문서

설치와 실행 순서는 [BUILD.md](BUILD.md)에 정리했다.

<details>
<summary>전체 기술 문서</summary>

### 현재 설계 (`docs/server/design`)

현재 구조와 보장 범위를 설명한다. 각 문서 첫머리에 요약과 현재 상태를 적었다.

- [MMORPG 서버 설계 결정](docs/server/design/DesignDecisions.md): 선택의 근거, 대안과 현재 한계
- 상태 전파: [Snapshot](docs/server/design/Snapshot.md) · [틱 처리](docs/server/design/Tick.md) · [IOCP Send 파이프라인](docs/server/design/IOCPSendPipeline.md) · [Profile 분리](docs/server/design/Profile.md)
- 스레드와 큐: [Work Queue Policy](docs/server/design/WorkQueue.md) · [Back Pressure Queue](docs/server/design/BackPressure.md) · [Vyukov Bounded MPMC Queue](docs/server/design/LockFreeQueue.md) · [Triple Buffer](docs/server/design/TripleBuffer.md)
- 네트워크와 세션: [ClientContext](docs/server/design/ClientContext.md) · [Ping 처리](docs/server/design/PingLoop.md) · [네트워크 Flood 탐지](docs/server/design/FloodDetect.md) · [Graceful Shutdown](docs/server/design/GracefulShutdown.md)
- 캐시와 DB: [캐시 설계](docs/server/design/CacheLib.md) · [캐시 ACID 설계](docs/server/design/CacheLib_ACID.md) · [WAL](docs/server/design/WAL.md) · [DB 설계](docs/server/design/DB.md) · [거래소 시스템](docs/server/design/Bazaar.md)
- 콘텐츠: [Skill](docs/server/design/Skill.md) · [Monster](docs/server/design/Monster.md)
- 운영: [모니터링](docs/server/design/Monitoring.md) · [로그 구조화](docs/server/design/StructuredLogging.md)

### 변경 기록 (`docs/server/refactoring`)

당시 구현을 기준으로 무엇을 왜 바꿨는지 남긴다. 현재 동작은 각 문서의 현재 상태에서 연결한 설계 문서를 따른다.

- [서버 리팩터링](docs/server/refactoring/ServerRefactoring.md): 변경 전후, 디자인 패턴 적용 사례, 판단 기준
- [코드 구조 탐색기를 활용한 리팩터링](docs/server/refactoring/CodeExplorerRefactoring.md)
- [AOI 적용](docs/server/refactoring/AOI.md) · [Zone 스레드에서 채팅 분리](docs/server/refactoring/ChatRefactor.md) · [ClientContext와 세션 관리 분리](docs/server/refactoring/ClientContextRefactor.md) · [Ping 기반 연결 종료를 네트워크 계층으로 이관](docs/server/refactoring/PingRefactor.md) · [DB 작업 전용 워커 분리](docs/server/refactoring/DBWorkerRefactor.md) · [ObjectPool 리팩터링](docs/server/refactoring/ObjectPool.md)

### 트러블슈팅 (`docs/server/troubleshooting`)

- [SessionManager 데드락](docs/server/troubleshooting/SessionManagerDeadLock.md) · [Vyukov Bounded MPMC Queue 디버그](docs/server/troubleshooting/LockFreeQueueDebug.md) · [ContextPool memory_order 디버그](docs/server/troubleshooting/MemoryOrderDebug.md) · [DummyTest 디버그](docs/server/troubleshooting/DummyTestDebug.md)

### 테스트·벤치마크 (`docs/server/testing`)

- 부하: [100명 부하 결과와 1,000명 접속 실패 분석](docs/server/testing/DummyTest.md) · [더미 클라이언트 I/O 병목 개선과 1,000~5,000명 부하 비교](docs/server/testing/DummyTest2.md) · [5,000명 접속 부하와 송신 큐·연결 종료 문제 분석](docs/server/testing/DummyTest3.md)
- 벤치마크: [작업 큐의 대기 방식·용량별 처리량 비교](docs/server/testing/Benchmark_WorkerQueue.md) · [Triple Buffer의 spin 제한·yield 적용 비교](docs/server/testing/Benchmark_TripleBuffer.md) · [WAL의 fsync 주기·writer 수별 처리량 비교](docs/server/testing/Benchmark_WAL.md) · [2,000명 밀집도·이동량별 Zone 틱 처리 시간 측정](docs/server/testing/Benchmark_ZoneTick.md)
- 캐시·거래소: [캐시 조회·변경·DB flush·LRU 통합 테스트](docs/server/testing/CacheLib_Test.md) · [DB 저장 전 크래시와 WAL 재시작 복구 검증](docs/server/testing/CacheDurabilityTest.md) · [거래소 구매·배송·정산·경합·크래시 복구 테스트](docs/server/testing/BazaarTest.md)
- 메모리: [ASan 부하·종료·단위 테스트의 메모리 오류 검사](docs/server/testing/ASAN.md)

### 개념 (`docs/server/concepts`)

- [memory_order](docs/server/concepts/memory_order.md) · [IOCP와 epoll](docs/server/concepts/IOCP&epoll.md)

### AI 활용 (`docs/ai`)

- [AI 활용](docs/ai/AI-REFLECTION.md) · [AI 에이전트로 만든 Unity 클라이언트](docs/ai/AI-AGENT.md) · [생성형 LLM 학습 정리](docs/ai/LLM.md)

</details>

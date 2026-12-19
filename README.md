# C++ MMORPG 서버

C++20과 Windows IOCP로 만든 개인 프로젝트다. 이동, 스킬, 몬스터, 인벤토리, 거래소, 채팅을 구현했다.
서버가 클라이언트 요청을 판정하고 여러 플레이어가 공유하는 월드 상태를 관리한다. 수천 명이 동시에 접속하고 한 플레이어의 시야에 수백 명이 들어오는 환경을 목표로, 상태 전파 비용과 스레드 간 작업 전달, DB 저장 전 장애 복구를 중점적으로 설계했다.

[포트폴리오 PPT](https://docs.google.com/presentation/d/1Sz7WlzlE4qYqyXO43ad0i0CYAFvzJMR2/edit?usp=sharing&ouid=104250523129405797740&rtpof=true&sd=true)

## 주요 설계

### Cell 단위 상태 전파

관심 영역(AOI)은 캐릭터가 속한 Cell을 중심으로 한 3×3 범위다. 각 Cell의 패킷 Chunk는 한 번만 만들고, 해당 Cell이 관심 영역에 들어오는 세션들이 공유한다. Delta Snapshot은 변경된 필드만 보내며, 5초 주기의 Full Snapshot으로 누락된 상태를 보정한다.

### Zone 스레드와 작업 전달

Zone마다 전용 워커가 이동·스킬·몬스터 갱신을 처리한다. 다른 스레드의 요청은 Zone 이벤트 큐로 전달한다. 별도의 Broadcast 워커가 Triple Buffer에서 전송 대상 목록을 읽어 송신한다.

### 역압 정책

기본 큐가 포화되면 일반 채팅은 버리고, 프로필 갱신은 지연 큐로 넘긴다. 지연 큐까지 차면 프로필 갱신은 접수를 거절하고, 캐릭터 상태 저장과 골드 입금은 별도 복구 로그에 기록을 시도한다.

### 서버 종료 정책

정상 종료 시 새 입력을 먼저 막고, Zone은 남은 접속 종료를 처리한 뒤 캐릭터 저장을 요청한다. 저장 요청을 받는 캐시·DB 워커는 큐에 남은 작업을 처리한 뒤 종료하고, 자원은 워커가 모두 멈춘 뒤 해제한다.

### Write-Back 캐시와 장애 복구

인벤토리·골드를 메모리에서 바꾼 뒤 모아서 DB에 쓴다. 인벤토리는 WAL로, 거래소 배송은 Outbox/Inbox로 장애에 대비한다. 아직 fsync하지 않은 로그는 OS 장애나 정전 시 유실될 수 있고, 거래소 등록 도중 크래시가 나면 아이템이 유실될 수 있다.

- [서버 설계 결정](docs/design/DesignDecisions.md): 상태 전파와 스레드 경계, 큐 포화·서버 종료·장애 복구 정책의 설계 근거와 보장 범위

## 잘못된 설계 판단

- **인벤토리 캐시 수명을 세션과 분리**: 인벤토리·골드를 세션과 무관한 캐시에 두어 LRU로 크기를 관리했고, Write-Back과 결합되면서 퇴출이 실패할 수 있는 DB 쓰기가 되었다. 접속 중에도 캐시 miss가 나면서 퇴출·비동기 로드 상태가 게임 규칙마다 분기를 만들었다. 세션 동안 캐릭터 데이터를 단일 소유자가 관리하는 구조가 더 적합했다.

## 테스트

- **단위 테스트**: Google Test로 큐·버퍼·객체 풀의 경계 조건과 동시 접근을 확인했다.
- **통합 테스트**: Google Test로 WAL 손상 복구와 DB에 연결한 캐시 동작을 확인했다.
- **벤치마크**: Google Benchmark로 작업 큐·Triple Buffer·WAL의 정책별 비용을 비교했다. Zone 틱 벤치마크에서는 2,000명의 배치와 이동 입력량을 바꾼 8개 조건에서 각각 1,200틱을 측정했다. 50ms를 넘긴 틱은 없었으며, 입력 대기·실제 송신·여러 Zone 동시 실행은 측정에서 제외했다.
- **장애 복구**: 지정한 지점에서 서버를 강제 종료하고, 재시작 후 인벤토리 복구와 거래소 아이템 중복 지급 여부를 확인했다.
- **5,000명 부하 테스트**: i5-14400F PC 한 대에서 서버·DB·더미 클라이언트·모니터링을 실행했다(루프백, 게임 Zone 4개). 접속과 동작은 유지됐지만 목표인 초당 20회 입력은 완전히 유지하지 못했다. CPU 비용은 스냅샷을 보내는 `WSASend` 경로에 집중됐다.
- **메모리 검사**: ASan을 적용한 2,000명 부하·종료 테스트와 단위 테스트에서 메모리 접근 오류가 보고되지 않았다. MSVC의 CRT Debug Heap으로 종료 시 미해제 블록 3종을 찾아 수정했고, 이후 더미 5,000명 접속 상태에서 정상 종료했을 때 누수 보고가 없었다.

## 구조

GameServer는 단일 프로세스로 실행한다. NetLibrary는 네트워크와 세션, CoreLib는 게임 로직, CacheLib는 캐시와 DB I/O를 담당한다. 공통 자료구조와 풀은 BaseLib, 로그와 세션 인증은 ExternalLib에 둔다. 로그인 서버는 Node.js, DB는 MySQL, 세션 저장소는 Redis를 사용한다.

![라이브러리 책임 및 의존 관계](images/Architecture_Server.png)

컴포넌트 생성과 의존성 주입은 서버 시작 지점과 각 라이브러리의 `Initializer`에 모았다.

### 서버 실행 흐름

![IOCP 수신과 요청 분기, 워커 처리, 스냅샷 송신, 캐시와 DB 연동 흐름](images/Server_Execution_Flow.png)

### NetLibrary — 네트워크와 세션

IOCP로 받은 데이터는 세션별 `ClientContext`에 누적하고, `NetPacketFilter`를 거쳐 CoreLib에 전달한다. CoreLib의 송신 요청은 `INetworkSender`로 받아 세션별 송신 순서와 버퍼 수명을 관리한다.

![IOCP 워커와 세션별 ClientContext를 연결하는 NetLibrary 구조](images/Architecture_NetLib.png)

### CoreLib — 게임 상태와 요청 처리

`PacketDispatcher`가 요청을 Zone과 NonSimulation 경로로 나눈다. Zone은 전용 워커에서 이벤트와 게임 상태를 처리하고, 비시뮬레이션 요청은 `NonSimulationDispatcher`가 기능별 Handler로 연결한다. `SessionManager`와 `SessionZoneTransition`이 세션·Zone 소속을 관리하며, 채팅·응답·스냅샷 송신은 별도 워커가 맡는다.

![패킷을 Zone 워커와 비시뮬레이션 처리로 나누는 CoreLib 구조](images/Architecture_CoreLib.png)

#### Zone 상태 — ZoneState Facade

CoreLib 내 `ZoneState`는 공유 월드 상태와 처리 객체를 소유하고, 외부에는 요청·틱 단위 API를 제공한다. 개별 판정은 하위 객체가 맡고, ZoneState는 여러 처리를 조율한다.

![Zone 틱 처리와 월드 상태 갱신을 조율하는 ZoneState 구조](images/Architecture_ZoneState.png)

- **실행:** ZoneThread가 ZoneTickRunner를 호출하고, Runner는 틱 시작 → 이벤트 처리 → 틱 마무리 → 상태 발행 순서로 실행한다.
- **경계:** 세션 검증·확정과 응답은 Handler에, 입퇴장·게임 상태 갱신·스냅샷 전파의 내부 절차는 ZoneState와 하위 객체에 둔다.

### CacheLib — 캐시와 DB 저장

`MessageDispatcher`가 요청을 기능별 Handler로 나누고, Handler와 저장소가 조회·변경을 처리한다. DB 작업은 `DBWorker`에 넘긴다. 인벤토리·골드의 변경 항목은 `CacheFlush`가 별도 워커에서 모아 저장한다. 인벤토리는 WAL로 DB 저장 전 장애에 대비한다.

![캐시 변경과 DB 작업을 분리하는 CacheLib 구조](images/Architecture_CacheLib.png)

## 서버 리팩터링

중복 처리와 클래스 책임, 의존성 경계를 점검하며 서버를 정리했다.

- StateManager의 세션 관리와 Zone 작업을 `SessionManager`와 `ZoneEventRouter`로 나눴다.
- 호출부가 필요한 기능을 인터페이스로 분리하고, 메시지·패킷 구성의 공통 처리를 모았다.
- CodeExplorer로 관계를 좁혀 보며 순환 의존과 책임 분리 후보를 확인했다.

- [서버 리팩터링](docs/refactoring/ServerRefactoring.md): 구조 변경 전후, 디자인 패턴 적용 사례와 판단 기준
- [코드 구조 탐색기를 활용한 리팩터링](docs/refactoring/CodeExplorerRefactoring.md): 의존 관계를 추적해 수정할 부분을 찾은 사례

## 트러블슈팅

재현 조건을 찾고, 생산 스레드 → 큐·버퍼 → 소비·반납 경로를 따라 원인을 좁힌 뒤, 같은 조건에서 재현 여부를 확인했다.

- **SessionManager 데드락**: SpinLock을 잡은 상태에서 같은 락을 다시 잡는 호출이 있었다. Context를 조회한 뒤 내부 작업은 NetHandler에서 처리하도록 옮겼다.
- **MPMC Queue 무한 대기**: 스레드 상태와 호출 스택을 따라가며 pop 이후 슬롯 sequence를 잘못 갱신한 부분을 찾았다.
- **메모리 가시성 오류**: 두 atomic을 교차 확인하는 코드에서 acquire/release만으로는 필요한 순서를 보장하지 못했다. seq_cst로 수정했다.

## CodeExplorer — 코드 구조 탐색기

서버 구조를 파악하고 리팩터링할 부분을 찾으려고 AI Agent를 활용해 만든 Clang 기반 C++ 코드 탐색 도구다. 관심 클래스·메서드만 골라 관계와 코드 위치를 확인할 수 있다.

- [CodeExplorer](https://joeunil.github.io/MMORPG/reports/server-project-map.html): 서버 코드의 클래스·메서드·모듈 관계를 살펴볼 수 있는 보고서
- [코드 구조 탐색기 사용 안내](Resources/CodeExplorer/README.md): 지도 조작과 코드 검사 기능

<img src="Resources/CodeExplorer/Screenshots/selected-core-classes.png" alt="관심 클래스만 선택해 연결 관계를 확인한 CodeExplorer 예시" width="760">

- **구조 탐색**: 클래스 지도·메서드 지도·클래스 내부 멤버 지도에서 필요한 관계를 좁혀 본다.
- **변경 후보 검토**: 순환 의존과 리팩터링·성능 개선 후보에서 관련 코드와 연결 근거를 확인한다.

## AI 활용과 클라이언트 개발

직접 만든 2D 클라이언트를 바탕으로 3D 쿼터뷰 전환과 가방·거래소 UI 구현을 AI 에이전트에 맡겼다. 기능 범위와 화면 방향은 직접 정하고, 실제 플레이로 지도 방향과 조작감을 확인했다.

- [Unity 클라이언트 구현 결과](https://joeunil.github.io/MMORPG/): 실제 플레이 화면과 기능별 구현 내용

<img src="docs/site/public/media/ai-agent-preview.png" alt="Unity 클라이언트 실제 사냥 화면" width="640">

## 실행 및 문서

- [빌드 및 실행](BUILD.md): 설치와 실행 순서
- [문서 안내](docs/README.md): 설계·리팩터링·테스트 기록·LLM 학습·공개 사이트 문서의 폴더 구조

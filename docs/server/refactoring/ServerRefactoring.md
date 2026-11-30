# 서버 리팩터링

**요약.** 서버에서 무엇을 무엇으로 바꿨는지와, 작업하며 정립한 판단 기준을 모았다. 『리팩터링 2판』·『C++ 소프트웨어 디자인』의 기법을 실제 코드에 적용하고 책임·실행 흐름·수정 비용이 어떻게 달라지는지 확인했다.  
**현재 상태.** 지금 구조와 보장 범위는 서버 설계 결정 문서가 기준이다. 이 문서에는 변경 전후와 판단 근거만 남긴다. CodeExplorer로 의존 관계를 찾아 고친 사례는 [코드 구조 탐색기를 활용한 리팩터링](CodeExplorerRefactoring.md)에 따로 정리했다.

- [1. 책을 읽기 전에 진행한 작업](#1-책을-읽기-전에-진행한-작업)
- [2. 디자인 패턴 적용 사례](#2-디자인-패턴-적용-사례)
- [3. 리팩터링 기준](#3-리팩터링-기준)

## 1. 책을 읽기 전에 진행한 작업

### Ping과 연결 종료

- **문제.** FIN 없이 응답이 끊기면 Core의 StateManager(현재 `SessionManager`·`ZoneEventRouter`로 분리)는 게임 세션만 정리할 수 있었다.
- **변경.** 네트워크 계층이 Ping/Pong과 타임아웃을 처리하고, IOCP에 소켓 종료를 요청한다.

→ [Ping 처리 이관](PingRefactor.md) · [Ping과 연결 종료](../design/PingLoop.md)

### ClientContext와 세션 관리

- **문제.** `ClientContext`에 세션 상태가 쌓이고, `NetHandler`와 `SessionManager`가 연결 매핑을 중복 관리했다.
- **변경.** `SessionManager`는 세션과 연결 조회를, `ClientContext`는 수신 데이터 누적과 패킷 뷰 수명을 담당한다.
- **재사용 조건.** 마지막 뷰 반환, 취소된 I/O 완료, 종료 통지까지 확인한다.

→ [ClientContext와 세션 관리 분리](ClientContextRefactor.md) · [세션 종료 데드락 분석](../troubleshooting/SessionManagerDeadLock.md)

### 채팅 전용 워커

- **문제.** 월드 채팅과 귓속말이 Zone 경계를 넘고, 채팅 전송이 시뮬레이션과 같은 스레드를 사용했다.
- **변경.** 전용 워커에 세션·Zone 변경을 이벤트로 전달하고 월드·Zone 채팅은 묶어서 보낸다.
- **소속 정보.** 재연결과 세션 갱신으로 처리할 수 있는 일시 상태라 durable 로그를 제거했다.

→ [Zone 스레드에서 채팅 분리](ChatRefactor.md)

### DB 전용 워커

- **문제.** Handler에서 DB 쿼리가 지연되면 같은 워커의 요청과 캐시 처리도 대기했다.
- **변경.** DB 호출은 전용 워커에 맡기고, 캐시 미스는 조회 중으로 예약한 뒤 완료 결과를 반영한다.
- **실패 처리.** 작업 등록이 거절되거나 실행이 실패하면 조회 예약과 대기 요청을 정리한다.

→ [DB 작업 전용 워커 분리](DBWorkerRefactor.md) · [작업 큐와 실패 처리](../design/WorkQueue.md)

### 고정 객체풀 전환

- **문제.** 부하 시험에서 I/O 지연으로 객체 반환이 늦어지고, 풀 고갈과 추가 할당이 반복됐다.
- **변경.** 예상 수요만큼 고정 풀을 확보하고 한도 초과 시 작업별 실패 정책을 적용한다. 고갈 시 풀 크기와 객체 반환 지연을 함께 확인한다.

→ [부하 시험과 고정 객체풀 전환](ObjectPool.md)

### FloodDetect 회귀 테스트

- 기존 구현에 단위 테스트를 추가하며 입력과 상태 변화를 추적했고, 탐지 조건의 결함을 찾아 고쳤다.
- 회귀 테스트를 변경 전후의 비교 기준으로 삼는다. 테스트가 다루는 동작의 범위에서 결과를 해석한다.

→ [기존 Flood 탐지 조건의 결함](../design/FloodDetect.md#기존-설계의-결함)

## 2. 디자인 패턴 적용 사례

기존 서버에 적용한 디자인 패턴과, 『C++ 소프트웨어 디자인』을 읽은 뒤 리팩터링하며 적용한 사례다.

### 어댑터 패턴 — DB 조회 결과 읽기

- **기존 문제.** DB 조회 결과를 MySQL 타입으로 반환해 Handler·Storage·WAL 복구 코드까지 드라이버 API에 의존했다.
- **목적.** 조회 결과를 읽는 계약을 서버 쪽에 두고, 드라이버별 변환과 소유권 처리를 분리한다.
- **적용.** 공통 결과 읽기 인터페이스를 정의하고, MySQL 어댑터가 실제 결과를 소유해 읽기 요청을 위임한다.
- **효과.** 기존 읽기 흐름과 parser 테스트를 유지하면서 결과 타입 의존성을 DB 계층으로 모았다. 다른 DB의 결과도 같은 인터페이스에 맞춰 제공할 수 있다.

분리 범위는 조회 결과 읽기다. 연결·쿼리·바인딩과 SQL 예외 처리의 MySQL 의존성은 남아 있다.

<details>
<summary>코드 보기</summary>

```cpp
class IResultReader {
public:
    virtual ~IResultReader() = default;

    virtual bool next() = 0;
    virtual uint64_t getUInt64(std::string_view column) const = 0;
    // 나머지 읽기 메서드 생략
};

class MySQLResultAdapter final : public IResultReader {
    std::unique_ptr<sql::ResultSet> result_;

public:
    explicit MySQLResultAdapter(std::unique_ptr<sql::ResultSet> result);
    ~MySQLResultAdapter() override;

    bool next() override;
    uint64_t getUInt64(std::string_view column) const override;
    // 나머지 읽기 메서드 생략
};

uint64_t MySQLResultAdapter::getUInt64(std::string_view column) const {
    const sql::SQLString label(column.empty() ? "" : column.data(), column.size());
    return result_->getUInt64(label);
}
```

[IResultReader.h](../../../CacheLib/DB/IResultReader.h) · [MySQLResultAdapter.cpp](../../../CacheLib/DB/MySQLResultAdapter.cpp)

</details>

### Modern C++ Visitor — 워커 큐 이벤트 처리

- **기존 문제.** 하나의 이벤트 구조체에 여러 이벤트의 필드를 함께 두고, enum에 따라 필요한 필드를 해석했다. 이벤트 종류와 데이터가 맞는지 호출부에서 관리해야 했다.
- **목적.** 이벤트별 데이터를 분리하고, 기존 워커와 처리 진입점의 실행 경계를 유지한다.
- **적용.** Chat·Zone·NonSimulation 이벤트를 개별 구조체와 `std::variant`로 표현한다. 기존 처리 진입점에서 타입별 Visitor로 처리 메서드에 연결한다. 람다나 이벤트별 Handler 클래스는 추가하지 않는다.
- **효과.** 이벤트 종류와 데이터가 타입으로 연결된다. 새 이벤트를 추가하면 variant 목록과 처리 오버로드를 함께 갱신하며, 처리 누락을 컴파일 단계에서 확인한다. 큐의 우선순위·종료 정책과 상태 소유권은 유지한다.

고전적인 Visitor의 가상 함수 기반 이중 디스패치 대신 `std::variant`와 `std::visit`을 사용한다. 이벤트 타입 집합은 컴파일 시 정해지고, 실제 저장된 타입에 맞는 처리는 실행 시 선택된다.

**선택하지 않은 구조.** 이벤트 전달 구조를 정리할 당시에는 공통 이벤트 인터페이스 상속, 이벤트 풀, 이벤트별 Handler와 Facade를 고려했다. 하지만 Zone의 진입·이전·거절 등은 같은 상태 전이 흐름에 연결되어 있어 이벤트마다 독립 Handler로 나누기 애매했다. 기존 처리 진입점이 있어 별도 Facade의 필요도 작았고, 이 방향은 할당·풀 수명 관리와 호출 경로만 늘린다고 판단했다. variant는 이벤트 저장을 위한 별도 힙 할당 없이 큐 슬롯에 값을 보관한다. 내부 문자열·포인터 대상의 할당은 별개이며, 슬롯 크기는 가장 큰 이벤트와 타입 구분·정렬 공간에 따라 정해진다.

<details>
<summary>코드 보기</summary>

```cpp
using NonSimulationEvent = std::variant<NonSimulationWorkEvent,
    NonSimulationDisconnectEvent, NonSimulationLobbyReturnEvent>;

// NonSimulationDispatcher 내부
struct EventVisitor {
    NonSimulationDispatcher& dispatcher;

    void operator()(NonSimulationWorkEvent& event) const;
    void operator()(NonSimulationDisconnectEvent& event) const;
    void operator()(NonSimulationLobbyReturnEvent& event) const;
};

// NonSimulationDispatcher.cpp
void NonSimulationDispatcher::Process(NonSimulationEvent& event) {
    std::visit(EventVisitor{*this}, event);
}

void NonSimulationDispatcher::EventVisitor::operator()(NonSimulationWorkEvent& event) const {
    dispatcher.ProcessPacket(std::move(event.work));
    event.work.reset();
}

void NonSimulationDispatcher::EventVisitor::operator()(NonSimulationDisconnectEvent& event) const {
    dispatcher.lifecycle->Disconnect(event.sessionID);
}

void NonSimulationDispatcher::EventVisitor::operator()(NonSimulationLobbyReturnEvent& event) const {
    dispatcher.lifecycle->ReturnToLobby(event.transfer);
    event.transfer.reset();
}
```

[NonSimulationEvent.h](../../../CoreLib/NonSimulation/NonSimulationEvent.h) · [NonSimulationDispatcher.cpp](../../../CoreLib/NonSimulation/NonSimulationDispatcher.cpp)

</details>

### Facade 패턴 — Zone 상태 처리

- **기존 문제.** ZoneState에 이동·전투·입퇴장·스냅샷 처리가 모여 있었다. 하위 객체로 나눈 뒤에도 외부에서 세부 메서드의 호출 순서와 조건을 조립해야 했다.
- **목적.** 개별 처리 책임을 분리하고, 호출자가 Zone 내부 절차를 몰라도 요청과 틱을 실행할 수 있게 한다.
- **적용.** ZoneState가 공유 데이터와 독립 처리 객체를 값 멤버로 소유한다. 외부에는 `ApplyAction`, `Respawn`, `BeginTick`·`EndTick`·`Publish`처럼 기능 단위 API를 제공하고, 내부에서 필요한 객체를 호출한다.
- **효과.** 리스폰의 마을/이동 분기와 틱 세부 순서가 ZoneState 안으로 모였다. 세션 검증·확정·응답은 Handler에 유지하고, 하위 객체는 필요한 데이터만 참조한다.

![이미지 로드 실패](../../../images/Architecture_ZoneState.png)

Facade는 하위 객체들의 사용 절차를 단순하게 제공한다. 이 사례에서는 상속이나 공통 가상 인터페이스를 추가하지 않고, 객체 소유와 호출 조합으로 구현했다. 개별 판정과 상태 갱신은 하위 객체에 두고 ZoneState에는 조율을 남겼다.

<details>
<summary>코드 보기</summary>

```cpp
void ZoneState::EndTick() {
    m_skills.ApplySkill();
    m_monsterController.UpdateMonster();
    FlushCheat();
}

ZoneState::RespawnResult ZoneState::Respawn(uint64_t sessionID, uint64_t characterID,
    uint64_t ownershipEpoch, bool replay, IZoneTransfer& zoneTransfer, ZoneChangeResult& result) {
    if (m_zoneID != TOWN_ZONE_ID)
        return m_lifecycle.StartRespawnTransfer(sessionID, characterID, ownershipEpoch, zoneTransfer)
            ? RespawnResult::TransferStarted : RespawnResult::Failed;
    return m_lifecycle.DescribeOrRespawnInTown(sessionID, characterID, replay, result)
        ? RespawnResult::RespawnedInTown : RespawnResult::Failed;
}
```

`TransferStarted`는 이동 접수 성공이다. `RespawnedInTown`도 월드 상태 복원 또는 재확인 결과이며, 이후의 세션 확정과 응답은 Handler가 수행한다.

[ZoneState.h](../../../CoreLib/World/ZoneState.h) · [ZoneState.cpp](../../../CoreLib/World/ZoneState.cpp) · [ZoneTickRunner.h](../../../CoreLib/World/Runtime/ZoneTickRunner.h)

</details>

## 3. 리팩터링 기준

책임과 상태 소유권, 실행 흐름을 명확하게 하고 필요한 만큼만 추상화하는 것을 기준으로 삼았다. 기법을 적용할 수 있는지보다 변경 이유와 유지할 동작을 설명할 수 있는지 확인했다.

### 3.1 기법 선택

#### 기법을 고르는 기준

- **책임과 실행 흐름.** 각 클래스의 역할과 호출을 따라가기 쉬워지는가?
- **실행 비용.** 객체 생성·메모리 할당·호출 빈도를 고려했을 때 해당 경로에 적합한가? 측정 결과와 예상 비용은 구분한다.
- **수정 범위와 복잡성.** 함께 바뀌는 코드를 한곳에 모을 수 있는가? 추가하는 추상화·상속·간접 호출이 문제 해결에 필요한가?
- **검증.** 변경 전후의 동작을 비교할 수 있는가? 기존 테스트와 데이터 비교 등으로 직접 영향을 확인하고, 빌드·테스트 통과와 실서버 실행 확인은 구분한다.

#### 디자인 패턴을 고르는 기준

- 해결할 문제와 함께 바뀌는 코드를 먼저 확인한다.
- 값이나 타입 차이를 구조체·함수 템플릿으로 표현할 수 있다면 먼저 그 방법을 검토한다. 상속과 동적 다형성은 실행 중 교체할 동작이나 독립된 책임이 필요한지 확인한 뒤 선택한다.
- 게임 서버에서는 클래스와 함수 이름에 도메인에서 맡는 역할을 드러내는 편이 자연스럽다고 생각한다.

#### 대안을 적용하고 되돌리는 기준

- 장비 로딩에 코루틴을 시험했지만, 캐시 적중·조회 중·DB 조회에 따라 완료 시점과 경로가 달랐다. 호출부는 간결해졌어도 이 경로들을 연결하는 수명 관리와 어댑터 코드가 복잡해져 기존 콜백 방식으로 되돌렸다.
- 중첩된 문법을 줄이는 것과 상태 분기를 줄이는 것은 구분한다. 호출부와 지원 코드를 함께 보고 전체 복잡성이 줄었는지 판단한다.
- 변경을 작게 나누고 대표 경로부터 검토한다. 가독성이나 수정 비용이 개선되지 않으면 적용한 기법을 유지하지 않는다.

### 3.2 책임과 의존성

#### 중복 로직과 공통 흐름

- **같은 규칙이 반복된다.** 규칙을 바꿀 때 여러 곳을 함께 수정해야 한다면, 기존 동작을 확인하고 그 변경을 할 때 공통 함수로 뽑는다.
- **처리 순서는 같고 값만 다르다.** 공통 함수에 값이나 본문 구조체를 넘긴다. 같은 연산을 여러 타입에 적용해야 할 때 C++ 함수 템플릿을 검토한다.
- **처리 순서는 같고 일부 동작이 다르다.** 함수 템플릿에 공통 순서를 정의하고, 달라지는 단계의 동작은 호출부에서 함수·람다·함수 객체로 넘긴다. 컴파일러는 전달된 타입에 맞춰 같은 함수 정의를 인스턴스화한다.
- **추출 후에도 흐름을 읽기 쉬워야 한다.** 검증이나 상태 전이처럼 의미 있는 작업 단위를 추출한다. 단순 전달이나 한 줄을 감싸는 메서드는 책임을 설명하는 데 도움이 되는지 확인하고, 호출 단계만 늘어나면 유지하지 않는다.

#### 컴포넌트 의존성

- 구조도에서 A와 C의 직접 연결을 줄이려고 B를 경유시켰다. B에 전달 전용 메서드와 의존성이 늘고 실제 호출 경로는 길어졌다.
- 작업을 요청할 책임이 있는 컴포넌트가 필요한 의존성을 직접 받는다.
- 컴포넌트를 생성하는 곳에서 연결 관계를 확인할 수 있게 한다.
- 인터페이스 도입은 분리하려는 책임과 교체할 대상을 기준으로 판단한다.

#### ISP와 책임 분리

- 인터페이스 파일이 늘어나면 복잡해질 것 같아 ISP 적용을 미뤘다. 호출부가 실제 사용하는 기능으로 인터페이스를 나누면서, 각 클래스가 요구하는 책임도 구체적으로 정리할 수 있었다.
- 역할별 하위 필터에 인터페이스를 두면 관리하기 쉽다.

#### 이름과 역할

- 리팩터링 중 클래스 이름으로 실제 역할을 설명하기 어려워진 지점을 발견했다. StateManager에서 Zone 작업을 분리하고 세션 관리 역할에 맞춰 `SessionManager`로 이름을 바꿨다.
- 이름과 역할이 맞지 않는 순간을 책임 분리나 이름 변경이 필요한 신호로 삼았다.

#### 운영 코드의 friend 접근

- 내부 상태에 직접 접근하던 일부 `friend` 관계를 제거하고, 필요한 동작과 인터페이스를 통해 요청하도록 정리했다. 운영 코드에는 `friend`를 사용하지 않는 기준을 세웠다.
- `Initializer`는 생성·의존성 연결을 간결하게 모으기 위해 예외로 뒀다. 벤치마크는 측정에 필요한 내부 상태 구성과 메서드 접근을 위해 테스트 전용 접근 클래스를 허용했다.

### 3.3 코드 수준

#### 메시지 본문과 공통 처리 분리

- `NonSimulationDispatcher`의 기능별 Handler와 `PacketWriter`에서 요청별 본문 구성과 공통 처리를 분리했다.
- **호출부**에서 본문 구조체를 채우고, **공통 함수**에서 버퍼 확보·헤더 작성·길이 설정을 처리한다.
- 같은 타입의 필드는 순서를 틀려도 컴파일될 수 있다. 의미가 헷갈리는 경우 멤버 이름을 명시한다.

#### 소유권과 비동기 작업 수명

- `AcquireScoped()`와 커스텀 deleter로 메시지가 풀에 반환되도록 했다. 정상 경로뿐 아니라 중간 반환과 실패 경로에서도 반납 책임을 확인한다.
- 외부 I/O 전에 필요한 요청 값을 복사하고 요청 메시지를 반납하도록 바꿨다. 응답 시에는 메시지를 새로 확보해, 느린 I/O 동안 풀 자원을 계속 점유하지 않게 했다. 응답 메시지 확보 실패도 처리 경로에 포함한다.
- 소유권 변경은 큐와 콜백의 계약을 함께 확인한다. 단순한 메서드 추출에서는 기존 반납 시점과 실패 응답을 유지하고, 수명 정책 변경은 별도로 검토한다.

#### 상태 전이와 컨테이너 접근

- 캐시 상태 변경과 LRU·dirty 등록처럼 함께 유지해야 하는 처리를 공통화했다. 잠금 범위와 상태 전이 순서는 보존한다.
- 존재 여부만 확인할 때는 `contains()`, 없을 때만 삽입할 때는 `try_emplace()`, 이미 찾은 항목을 삭제할 때는 `erase(iterator)`를 사용해 의도를 드러냈다.
- STL 메서드 치환 자체를 목표로 삼지 않는다. 기존 코드보다 의미가 잘 드러나지 않는 변경은 되돌리고, 같은 검색이나 삽입을 반복하는 부분을 우선 정리한다.

#### 타입과 데이터 정의

- 정수로 전달하던 statement ID를 `enum class`로 바꾸고, DB별 쿼리 매핑과 접속 설정을 모았다. 공통 연결 절차는 `DBConnection` 템플릿에 두고 DB별 차이는 Config 구조체로 전달했다.
- 스킬의 action과 flag에도 이름을 부여해 숫자의 의미를 호출부에서 해석해야 하는 부담을 줄였다.
- 아이템·성장·스킬·몬스터 정의를 CSV로 옮기고 시작 시 읽어 검증하도록 바꿨다. 데이터 정의와 런타임 처리 코드를 분리하되, 필드·값 범위·참조 ID가 유효한지 확인한 뒤 사용한다.

#### private 멤버 테스트

- `public` 전환, `protected` 전환 후 테스트에서 상속, 테스트용 매크로, `friend`를 비교했다. 필요한 내부 상태를 만들 때 접근 범위를 테스트에 한정할 수 있어 `friend`를 골랐다.
- 책에서 제안한 별도 클래스 추출은 로직 자체에 독립된 책임이 있을 때 검토한다. 공개 동작으로 검증할 수 있는지 먼저 확인하고, `friend`가 필요하면 내부 구조 변경과 테스트가 함께 바뀔 수 있음을 고려한다.

## 리팩터링 기록 목록

당시 구현을 기준으로 무엇을 왜 바꿨는지 남긴다. 현재 동작은 각 문서 첫머리의 현재 상태에서 연결한 설계 문서를 따른다.

- [코드 구조 탐색기를 활용한 리팩터링](CodeExplorerRefactoring.md) · [CodeExplorer 사용 안내](../../../Resources/CodeExplorer/README.md)
- [AOI 적용](AOI.md) · [Zone 스레드에서 채팅 분리](ChatRefactor.md) · [ClientContext와 세션 관리 분리](ClientContextRefactor.md) · [Ping 기반 연결 종료를 네트워크 계층으로 이관](PingRefactor.md) · [DB 작업 전용 워커 분리](DBWorkerRefactor.md) · [ObjectPool 리팩터링](ObjectPool.md) · [유저 이름 처리(Profile 분리)](Profile.md)

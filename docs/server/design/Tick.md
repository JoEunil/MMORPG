# Tick 처리

## 1. 개요
**요약.** Zone 워커가 50ms(`GAME_TICK`) 주기로 이벤트·게임 상태·Snapshot을 처리하는 틱 루프와 대기 보정 방식이다.  
**현재 상태.** 한 틱에 Zone 이벤트를 최대 2,000개 처리하고, 남은 시간이 15ms보다 길 때만 `sleep_for()`로 대기한다. Full Snapshot은 5초 주기다.  

게임 로직에서 Tick은 시간 단위로 게임 상태를 갱신하고 클라이언트에 동기화하기 위한 기준점을 의미한다.  
틱 단위로 서버는 캐릭터 상태, 스킬, 몬스터 행동, Snapshot 전송 등을 처리하여 게임 로직의 일관성을 유지한다.

## 2. 목적
Tick 처리의 주요 목적은 다음과 같다.
1. 게임 로직 일관성 유지
- 스킬 쿨다운, DPS, 몬스터 AI, 이벤트 처리 등 시간 기반 계산을 정밀하게 수행
2. Snapshot 전송 주기 보정
- Delta / Full Snapshot 주기를 Tick 기준으로 관리하여 클라이언트와의 상태 동기화를 일정하게 유지
3. 서버 부하 조절 및 Tick 보정
- Tick 지연을 보정하여 일정한 주기(GAME_TICK)로 로직 처리
- CPU burst 방지

## 3. Tick 처리 흐름
`ZoneEventRouter`가 Zone별 `ZoneState`와 `ZoneThread`를 소유한다. ZoneThread가 주입받은 `ZoneTickRunner`를 호출하고, Runner는 ZoneState의 틱 단계 API 사이에서 이벤트를 처리한다.

1. **BeginTick:** 스킬·아이템·패링의 쿨다운과 활성 스킬의 틱을 갱신하고 이동 예산을 보충한다.
2. **Zone 이벤트:** BackPressure queue의 `Dequeue()`로 기본·지연 작업을 합쳐 최대 2,000개 처리한다. 패킷뿐 아니라 Zone 이동·거절, 진입, 리스폰, 프로필 갱신, bootstrap, 접속 종료를 처리한다.
3. **EndTick:** 스킬 Phase 적용 → 몬스터 갱신 → 치트 반영 순서로 실행한다.
4. **Publish:** EndTick 후 발행 시점을 확인한다. 5초 Full 주기가 되면 Full, 아니면 Delta 주기를 확인하고 각각 캐릭터 → 몬스터 → Action 순서로 발행한다. None이면 발행하지 않으며, 송신은 Broadcast 워커에 맡긴다.
5. **대기 보정:** 틱 소요 시간을 빼고 남은 시간이 15ms보다 크면 `sleep_for()`를 호출한다. `lastTick += GAME_TICK`으로 다음 기준을 유지한다.

아이템 사용과 장비 처리도 Zone 패킷 경로에서 실행한다. 가변 게임 상태에는 담당 Zone 워커만 접근하므로 `ZoneState`에 mutex를 두지 않는다. 종료할 때는 남은 접속 종료 이벤트를 처리하고, 해당 Zone의 캐릭터 저장을 요청한 뒤 워커가 끝난다.

`sleep_for()`의 실제 복귀 시점은 OS 스케줄링에 영향을 받는다. 위의 15ms는 현재 코드의 대기 조건이다.

## 4. 타이머 해상도

### 현재 상태

이 프로젝트는 타이머 해상도를 조정하지 않고 Windows 기본값(약 15.6ms)을 그대로 사용한다.

- Zone Tick은 `lastTick += GAME_TICK`으로 누적 보정하므로 드리프트가 쌓이지 않는다. 개별 틱 간격은 흔들려도 장기 평균은 유지되며, 5,000명 부하 테스트에서 TPS 19~21로 확인했다.  
- `External::CachedClock`은 `steady_clock`을 캐시하며 루프마다 `sleep_for(1ms)`를 호출한다. 실제 갱신 간격은 OS 스케줄링에 따라 더 길어질 수 있다. Ping은 `ICachedClock`으로 값을 읽으며 RTT는 로깅과 클라이언트 표시에 사용한다. 현재 구현의 갱신 간격을 별도로 재측정한 결과는 아니다.

### 해상도를 올리는 두 가지 방법

| | `timeBeginPeriod(1)` | high-resolution waitable timer |
|---|---|---|
| 방식 | 주기적 클럭 인터럽트 주기 자체를 변경 (15.6ms → 1ms) | 하드웨어 타이머에 만료 시각을 직접 등록 |
| 인터럽트 발생 | 타이머 유무와 무관하게 초당 1000회 고정 | 실제 만료 시점에만 발생 |
| 인터럽트당 비용 | 스케줄러 틱 전체 (타임슬라이스 회계, 만료 스캔) | 해당 타이머 처리만 |
| 비용 기준 | **시간**에 비례 | **요청한 타이머 수**에 비례 |
| 영향 범위 | Windows 10 2004부터 프로세스 단위 (이전에는 전역) | 프로세스 내부 |

해상도 상한은 `timeBeginPeriod`가 정수 ms를 받으므로 **1ms가 최대**이고, waitable timer는 만료 시각을 **100ns 단위**로 받는다. 다만 실제로 깨어나는 정밀도는 스케줄링 지연이 지배하므로 API 단위만큼 나오지는 않는다.  

`timeBeginPeriod`는 틱 주기를 100ms로 늘려도 인터럽트가 1000Hz 그대로지만, waitable timer는 요청한 만큼만 비용을 낸다.  
또한 Windows 8부터 커널이 타이머를 만료 시각순 정렬 리스트와 coalescing으로 관리하므로 대기 스레드가 많아도 전체를 스캔하지 않는다.  

따라서 **`CREATE_WAITABLE_TIMER_HIGH_RESOLUTION`(Windows 10 1803+) 이 우선 선택지**다. 
전역 클럭 주기를 바꾸지 않으므로, 타이머를 쓰지 않는 다른 프로세스에 비용을 전가하지 않는다.  

### 언제 필요한가 — 되감기(lag compensation)

같은 MMORPG라도 전투 방식에 따라 요구 정밀도가 다르다.  

논타겟·핵앤슬래시 계열은 타격 판정이 빠르고 조밀해서, 서버가 **클라이언트가 그 화면을 봤던 시점으로 월드 상태를 되감아** 판정하는 lag compensation이 들어가는 경우가 있다.   
RTT로 되감을 시점을 추정한다면 시각 측정 오차도 판정 오차에 영향을 준다. 실제 오차는 캐시 갱신 간격뿐 아니라 네트워크 비대칭, 스케줄링 지연, 보간 방식 등에 따라 달라진다.

고해상도 대기는 검토할 수 있는 대안이다. 이 프로젝트에서는 적용 전후의 RTT 오차나 판정 정확도를 측정하지 않았으므로, 특정 ms 수준으로 줄어든다고 단정하지 않는다. 먼저 실제 갱신 간격과 판정에 필요한 정밀도를 확인해야 한다.

### 결론

현재는 되감기 판정이 없고 RTT가 게임 로직에 관여하지 않으므로 적용하지 않는다.
되감기나 RTT 기반 판정을 검토할 때는 `CachedClock`의 실제 갱신 간격과 호출부 요구 정밀도를 함께 확인한다. 고해상도 대기는 대안이며 현재 코드에는 적용하지 않았다.

## 5. 클라이언트 송신 틱과 수신 처리
처음에는 수신도 서버 틱처럼 한 틱씩 순서대로 처리하면 화면이 자연스러워질 것으로 생각해 별도의 수신 큐와 50ms 처리 루프를 두었다. 이후 예측과 러버밴딩을 조정하면서 이 수신 지연은 남아 있었다. 하지만 네트워크 도착 간격은 일정하지 않고, 고정 대기는 패킷을 다시 묶어 처리할 뿐 서버의 원래 틱 간격을 복원하지 못한다. 따라서 수신 틱을 제거하고 기존 소켓 수신 핸들러로 통합했다.

- **송신:** Move 같은 지속 입력은 기존 별도 송신 틱으로 보낸다. 이 주기는 화면 프레임과 다르다.
- **수신:** TCP에서 완전한 패킷이 조립되면 도착 순서대로 바로 해석한다. TCP 조각 하나를 패킷 하나로 취급하지 않으며, 별도 50ms 수신 대기는 두지 않는다. 패킷 검증·연결 종료 처리는 유지한다.
- **화면 반영:** 수신 스레드에서 Unity 오브젝트를 직접 변경하지 않는다. 기존 메인 스레드 전달 경로로 상태를 반영하고 프레임마다 화면을 그린다.
- **내 캐릭터:** 로컬 입력에 따른 예측과 서버 확정 상태의 보정은 수신 주기와 별개다. 수신 틱 제거가 예측/러버밴딩까지 해결했다는 뜻은 아니다.
- **원격 엔티티:** 현재 AI Agent Unity 클라이언트는 최근 좌표 표본을 저장하고 과거 시각을 렌더하는 보간을 사용한다. 이전의 ‘마지막 좌표를 향한 스무딩만 사용’ 설명과 구분한다. 수신 틱 제거 단계에서는 보간을 바꾸지 않았고, 후속 개선에서 최근8개 좌표를150ms 지연해 보간하도록 조정했다. 메인 스레드 큐 대기 시간도 좌표 표본 시각에서 빼서 같은 프레임에 처리된 패킷의 수신 간격을 보존한다. 서버 시각이 없는 현재 패킷에서 네트워크 자체의 묶음 도착까지 복원하는 것은 아니다.

## 6. 참고
- [ZoneThread.cpp](../../../CoreLib/World/Runtime/ZoneThread.cpp) — 주기·대기·종료
- [World.Runtime.EventRouter-TickRunner.ixx](../../../CoreLib/World/Runtime/World.Runtime.EventRouter-TickRunner.ixx) — 이벤트 루프·집계
- [ZoneState.cpp](../../../CoreLib/World/ZoneState.cpp) — 틱 단계 내부 순서
- [World.Runtime.Handler.ixx](../../../CoreLib/World/Runtime/World.Runtime.Handler.ixx) — 이벤트 처리
- [World.Runtime.EventRouter.ixx](../../../CoreLib/World/Runtime/World.Runtime.EventRouter.ixx) — Zone별 소유와 요청 경계
- [CachedClock.ixx](../../../ExternalLib/CachedClock.ixx) · [Interface.ICachedClock.ixx](../../../CoreLib/Interface/Interface.ICachedClock.ixx)
- [PingLoop](PingLoop.md) — RTT 측정 경로

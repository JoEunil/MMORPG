# Tick 처리

## 1. 개요
**요약.** Zone 워커가 50ms(`GAME_TICK`) 주기로 이벤트·게임 상태·Snapshot을 처리하는 틱 루프와 대기 보정 방식이다.  
**현재 상태.** 한 틱에 Zone 이벤트를 최대 2,000개 처리하고, 남은 시간이 15ms보다 길 때만 `sleep_for()`로 대기한다.

스킬 쿨다운, 몬스터 AI, 버프 지속 시간 같은 시간 기반 로직은 모두 틱 단위로 진행한다. Snapshot 전송 주기도 틱 루프에서 정한다.

## 2. Tick 처리 흐름
`ZoneThread`가 매 틱 `ZoneTickRunner`를 호출하고, Runner는 `ZoneState`의 틱 단계 사이에서 이벤트를 처리한다.

1. **BeginTick.** 스킬·아이템·패링의 쿨다운과 활성 스킬의 경과 틱을 갱신하고, 이동 예산을 보충한다.
2. **Zone 이벤트.** BackPressure 큐에서 기본·지연 작업을 합쳐 최대 2,000개 처리한다. 패킷뿐 아니라 Zone 이동, 진입, 리스폰, 프로필 갱신, bootstrap을 처리하고, 그 뒤에 접속 종료 전용 큐를 모두 비운다.
3. **EndTick.** 스킬 Phase 적용 → 몬스터 갱신 → 치트 반영 순서로 실행한다.
4. **Publish.** 5초가 지났으면 Full, 50ms가 지났으면 Delta를 발행하고, 둘 다 아니면 발행하지 않는다. 송신은 Broadcast 워커가 맡는다.
5. **대기 보정.** 남은 시간이 15ms보다 크면 `sleep_for()`로 기다린다. 틱 지연이 1틱(`GAME_TICK`) 이하이면 `lastTick += GAME_TICK`으로 누적해 장기 평균 주기를 유지하고, 1틱을 넘게 크게 밀리면 `lastTick = now`로 기준 시각을 재설정해 연속 틱 폭주(catch-up burst)를 막는다. 틱이 50ms 넘게 밀리면 경고 로그를 남긴다.

가변 게임 상태에는 담당 Zone 워커만 접근하므로 `ZoneState`에 mutex를 두지 않는다. 종료할 때는 남은 일반 이벤트를 버리고, 접속 종료 이벤트를 처리한 뒤 남은 캐릭터의 저장을 요청하고 워커를 끝낸다.

## 3. 타이머 해상도

이 프로젝트는 타이머 해상도를 조정하지 않고 Windows 기본값(약 15.6ms)을 사용한다. `sleep_for()`의 실제 복귀 시점은 OS 스케줄링에 따라 흔들리지만, 기준 시각을 누적 보정하므로 드리프트는 쌓이지 않는다. 5,000명 부하 테스트에서 TPS는 19~21로 유지됐다.

해상도를 올리는 방법으로는 `timeBeginPeriod(1)`과 high-resolution waitable timer를 검토했다.
- `timeBeginPeriod(1)`은 클럭 인터럽트 주기 자체를 1ms로 바꾸므로, 타이머를 쓰지 않아도 초당 1,000회 인터럽트 비용이 생긴다.
- `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION`(Windows 10 1803+)은 만료 시각에만 인터럽트가 발생하고 전역 클럭 주기를 바꾸지 않아, 필요해지면 이쪽이 우선 선택지다.

지금은 적용하지 않았다. 과거 시점으로 월드를 되감아 판정하는 lag compensation이 없고 RTT가 게임 로직에 관여하지 않아, 틱 간격이 조금 흔들려도 판정에 영향이 없기 때문이다. 되감기 판정을 도입하면 시각 측정 정밀도와 함께 다시 검토한다.

## 4. 클라이언트 수신 처리
처음에는 클라이언트도 별도 수신 큐와 50ms 처리 루프를 두어 서버 틱처럼 한 틱씩 처리했다. 하지만 네트워크 도착 간격은 일정하지 않고, 고정 대기는 패킷을 다시 묶을 뿐 서버의 원래 틱 간격을 복원하지 못했다. 그래서 수신 틱을 없애고, 완전한 패킷이 조립되면 도착 순서대로 바로 해석하도록 바꿨다.

- 이동 같은 지속 입력은 화면 프레임과 별개인 송신 주기로 보낸다.
- 수신 스레드는 Unity 오브젝트를 직접 바꾸지 않고, 메인 스레드로 상태를 넘겨 프레임마다 반영한다.
- 원격 엔티티는 최근 좌표 8개를 150ms 지연해 보간한다. 내 캐릭터의 예측과 서버 보정은 수신 처리와 별개다.

## 5. 참고
- [ZoneThread.cpp](../../CoreLib/World/Runtime/ZoneThread.cpp): 주기·대기·종료
- [World.Runtime.EventRouter-TickRunner.ixx](../../CoreLib/World/Runtime/World.Runtime.EventRouter-TickRunner.ixx): 틱 단계와 이벤트 처리
- [ZoneState.cpp](../../CoreLib/World/ZoneState.cpp): 틱 단계 내부 순서

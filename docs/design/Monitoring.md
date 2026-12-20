# 구조화 로그와 모니터링

## 1. 개요
**요약.** 로그를 key-value 구조로 남기고, 성능 지표를 같은 형식으로 수집해 Grafana로 보는 구성이다.  
**현재 상태.** 서버 내부 수집기가 지표를 1초마다 로그 파일로 남기고, Promtail → Loki → Grafana 경로로 조회한다.

## 2. 목적
- TPS, 접속자 수, 객체풀 잔량 같은 성능 지표를 실시간으로 보고 병목 구간을 찾는다.
- 일반 로그도 같은 구조화 형식으로 남겨 디버깅에 쓴다. 멀티스레드 동작, Cell/Zone 단위 공간 분리, 몬스터 AI 때문에 문자열 로그로는 원인을 추적하기 어려웠다.

## 3. 구조화 로그

__사용 도구__
- spdlog: 로그 출력
- nlohmann::json: JSON 직렬화
- Promtail · Loki · Grafana: 로그 수집 · 저장 · 시각화

__로그 형식__
```cpp
return nlohmann::json{
    {"timestamp", ts},      // 밀리초 단위 시각
    {"event", event},       // 이벤트 종류 (클래스 구분)
    {"thread_id", thread_id},
    {"msg", msg},           // 발생 지점 (메서드 구분)
    {"data", data}          // key-value 부가 데이터
}.dump();
```

__로그 종류__
- 시스템: 프로세스 시작·종료, 스레드 생성·종료, 구성 요소 초기화
- 게임 플레이: Zone 이동 요청 (현재는 최소한으로만 남긴다)
- 오류: 함수 이름, 스레드, 예외 내용
- 성능: 1초 단위로 집계한 지표 (5절)

__기록 원칙__
- 로그는 주체가 분명한 상위 레이어에서 남긴다. 예를 들어 RingBuffer는 로그를 남기지 않고, 세션 ID를 아는 ClientContext가 남긴다.
- 초당 수백 번 이상 도는 경로에서는 매번 로그를 남기지 않고, 카운터로 집계해 1초마다 한 번 기록한다.

## 4. 수집 경로
1. **서버 수집기.** `NetPerfCollector`와 `CorePerfCollector`가 전용 스레드에서 1초마다 카운터를 읽어 로그로 남기고 0으로 초기화한다.
2. **Promtail.** 로그 파일에 새로 추가된 내용을 읽어 Loki로 보낸다.
3. **Loki.** 로그를 시계열로 저장하고 label로 검색한다.
4. **Grafana.** Loki에 쿼리해 대시보드 그래프를 그린다.

## 5. 모니터링 지표
![이미지 로드 실패](../../images/2000_grafana_latest.png)
> Grafana 대시보드

__네트워크__

| 지표 | 내용 |
|---|---|
| connection | 현재 연결 수 |
| contextPool · overlappedPool · packetPool · bigPacketPool · giantPacketPool | 객체풀 잔량. 병목이 생기면 여기서 고갈이 먼저 보인다 |
| flushQueue | 연결이 끝나 반납을 기다리는 ClientContext 수 |
| jitter | RTT가 세션별 기준을 크게 넘은 횟수. 판정 방식은 [Ping 처리](PingLoop.md)에 정리했다 |
| iocp worker recv | IOCP 워커별 수신 완료 처리 수. 워커 사이에 작업이 고르게 나뉘는지 확인한다 |

__송신__

| 지표 | 내용 |
|---|---|
| chatSendCnt | 채팅 송신 수 (수신 대상 수 반영) |
| broadcastEnqueueCnt · broadcastPopCnt | Broadcast 작업 큐에 넣은 수와 꺼낸 수 |
| broadcastSendCnt | Broadcast 송신 수 (수신 대상 수 반영) |
| broadcastWorkDropCnt | Broadcast 작업 큐가 가득 차 버린 작업 수 |

__Zone별__

| 지표 | 내용 |
|---|---|
| tick | 1초 동안 실행한 틱 수 (TPS) |
| packetProcessed | 처리한 입력 패킷 수 |
| characterCount · monsterCount | Zone 안의 캐릭터 수와 몬스터 수 |
| actionFieldCount | Cell에 기록된 `ActionResult` 필드 수. 수신자 수나 실제 송신 수가 아니다 |
| deltaFieldCount · monsterDeltaFieldCount | 캐릭터와 몬스터의 Delta 필드 수 |
| hitCount | 스킬 판정에서 적중한 횟수 |
| zoneWorkDropCount | Zone 이벤트 큐가 접수를 거절한 횟수 |

## 6. TPS 측정
스킬 시전, 쿨타임, 자원 회복, 버프 지속 시간, 몬스터 AI는 모두 틱 단위로 진행한다. TPS가 떨어지면 스킬 반응과 몬스터 AI가 느려지므로, TPS를 Zone 스레드의 상태를 보는 핵심 지표로 삼았다.

- Zone 스레드가 틱마다 수집기의 카운터를 1 늘린다.
- 수집기는 카운터를 기록하고 0으로 초기화한 뒤 1초 동안 대기한다.
- 기록에 걸리는 시간 때문에 측정 간격이 정확히 1초와 맞지 않아, 20Hz 서버에서 TPS는 보통 19~21로 기록된다.

## 7. 참고
- [NetPerfCollector](../../NetLibrary/PerfCollector.ixx)
- [CorePerfCollector](../../CoreLib/PerfCollector.ixx)
- [Logger.ixx](../../ExternalLib/Logger.ixx)
- [Logger.JsonFormatter.ixx](../../ExternalLib/Logger.JsonFormatter.ixx)

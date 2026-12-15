# Ping Loop

## 1. 개요
**요약.** 네트워크 계층에서 Ping/Pong으로 세션 생존을 판단하고, IOCP 워커·NetHandler·ClientContext의 호출 스택 위험을 피하려고 Ping loop에서 연결을 종료하는 설계를 정리한다.  
**현재 상태.** `PingManager`가 미응답 횟수를 세고 `PING_COUNT_LIMIT`(5)에 도달하면 IOCP에 소켓 종료를 요청한다. Pong으로 잰 RTT는 다음 Ping에 담아 보낸다.

## 2. Ping / Pong 처리 개요

- Ping은 주기적으로 전송되어 세션의 생존 여부를 확인한다.
- Pong 수신 시 세션은 정상 상태로 간주되며,
  Ping 누적 카운트는 초기화된다.
- 일정 횟수 이상 Pong 미수신 시 세션은 종료 대상이 된다.
- Ping loop가 shard 아래에서 생존 여부를 복사한 뒤 미응답 카운트를 1 증가시킨다. `PING_COUNT_LIMIT`(현재 5)에 도달한 채 다음 점검까지 Pong이 없으면 종료한다. 카운트는 임계치에서 포화시켜 정수 wrap을 방지한다.
- Pong 수신 시 RTT를 측정하여 다음 Ping 패킷에 담아 클라이언트에서 나타낼 수 있도록 한다.

## 3. 종료 호출의 잠금·수명 조건

수신 처리 중에는 ClientContext가 호출 스택에서 버퍼를 사용하고 있을 수 있다. 그 상태에서 `ClientContext → AbortSocket → NetHandler → ClientContext`로 다시 진입하면 잠금 재획득이나 사용 중인 버퍼의 정리 문제가 생길 수 있다. 종료 호출 시점에는 Context 잠금과 버퍼 참조의 수명 조건을 확인해야 한다. IOCP 워커에서의 모든 종료 호출을 금지한다는 뜻은 아니다.

## 4. 종료 사유별 경로

| 사유 | 종료 요청 위치와 조건 |
|---|---|
| Pong 미응답 | `PreparePing()`이 shard lock 아래에서 생존 여부를 복사하고 미응답 카운트를 증가시킨다. Ping 전용 스레드는 shard lock을 놓은 뒤 IOCP에 종료를 요청한다. |
| 잘못된 수신 패킷 | Context의 검증 결과를 받은 NetHandler가 Context mutex를 해제한 뒤 즉시 종료를 요청한다. Ping 점검까지 기다리지 않는다. |
| Flood 허용량 초과 | 패킷 조립 전 NetHandler에서 종료를 요청하여 후속 수신 작업을 중단한다. [Flood 탐지](FloodDetect.md) 참고. |

Ping 종료 요청에는 스냅샷의 session ID도 전달한다. 점검 이후 같은 소켓 핸들이 새 연결에 재사용되어도 이전 세션의 종료 요청이 새 연결을 종료하지 않도록 `Disconnect`가 ID를 재확인한다. Context의 재사용 조건은 [ClientContext](ClientContext.md)를 따른다.

## 5. 네트워크 계층으로 옮긴 이유

초기에는 CoreLib의 StateManager가 세션 매핑을 바탕으로 Ping과 세션 종료를 처리했다. 이 구조에서는 FIN 없이 연결이 끊기면 게임 세션은 정리할 수 있어도, 소켓 종료는 직접 요청할 수 없었다.

PingManager를 NetLibrary에 두고 Ping/Pong과 미응답 판단을 맡겼다. IAbortSocket을 통해 IOCP에 소켓 종료를 요청하고, 종료 시 Context의 잠금과 버퍼 참조가 남아 있지 않은지 확인한다. 게임 세션 관리와 소켓 생존 판단의 책임을 연결 계층의 인터페이스로 나눴다.

이 변경으로 네트워크 계층에 Pong 분류와 Ping 생성 경로가 추가됐다. 현재 종료 요청 위치와 session ID 재확인은 위 표의 수명 조건을 따른다.

[초기 책임 이관 PR](https://github.com/JoEunil/MMORPG/pull/1) · [RTT 처리와 Ping 전용 경로 PR](https://github.com/JoEunil/MMORPG/pull/9)

## 6. Jitter 판정

Pong으로 RTT를 잴 때마다 세션별 `Jitter` 객체가 측정한 RTT를 지금까지의 기준값(RTO)과 비교한 뒤, TCP의 Jacobson/Karels 방식으로 기준값을 갱신한다. RTT가 기준값보다 크면 jitter 횟수를 1 늘리고, 모니터링 지표로 1초마다 기록한다.

```
SRTT   = 7/8 × SRTT + 1/8 × RTT           // RTT의 지수 가중 이동 평균(EWMA)
RTTVAR = 3/4 × RTTVAR + 1/4 × |SRTT − RTT| // 평균에서 벗어난 정도
RTO    = SRTT + 4 × RTTVAR
```

첫 측정에서는 비교할 기준값이 없으므로 급증으로 세지 않고, SRTT를 RTT로, RTTVAR를 RTT의 절반으로 둔다.

- **갱신 전 기준값과 비교.** 처음에는 이번 RTT를 반영해 갱신한 뒤 비교했다. 그러면 기준값이 이번 RTT보다 항상 커져서, 평소의 5배 지연도 jitter로 세지 못했다. 그래서 갱신하기 전의 기준값과 비교하도록 고쳤다. 그 이전의 jitter 기록은 급증을 거의 반영하지 않으므로 이후 수치와 비교하지 않는다.
- **절대값 대신 세션별 기준.** 처음에는 RTT의 절대값으로 판단했지만, 회선이 느린 유저는 항상 기준을 넘게 된다. 그래서 세션마다 자기 평균에서 크게 벗어난 경우만 센다.
- **해석.** jitter 횟수가 갑자기 늘었는데 IOCP 워커 지표가 정상이면, 서버보다 서버와 가까운 네트워크 장비 쪽 문제일 가능성이 높다.

## 7. 참고
- [Session.Ping.ixx](../../NetLibrary/Session/Session.Ping.ixx)
- [ClientContext.Jitter.ixx](../../NetLibrary/ClientContext/ClientContext.Jitter.ixx)
- [PingManager.cpp](../../NetLibrary/Session/PingManager.cpp)

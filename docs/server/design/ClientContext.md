# ClientContext

## 1. 개요
**요약.** TCP 스트림으로 받은 데이터를 누적해 패킷 단위로 나누고, 처리가 끝난 버퍼 조각을 반환하는 수신 Context의 구조다.  
**현재 상태.** `ClientContext`는 RingBuffer로 수신 데이터를 누적하고 공통 헤더 검증과 스트림 분리만 맡는다. 세션 상태는 `SessionManager`가 관리하며, 사용 중인 작업·pending RECV가 모두 끝나고 종료 통지가 완료돼야 `ClientContextPool`에서 재사용한다.  

TCP 수신 처리 시 누적버퍼 처리를 위해 사용되는 ClientContext를 설명하는 문서이다.

##  2. TCP vs UDP 메시지 처리
![이미지 로드 실패](../../../images/TCP&UDP.png)
> TCP와 UDP 패킷 처리 차이  

UDP
- 메시지 단위 프로토콜
- 애플리케이션이 보낸 단위(데이터그램)가 그대로 전달됨
	- recv 호출 시 한 번에 보낸 단위 그대로 읽음
- MTU보다 큰 경우 IP 레벨에서 fragment → 수신 시 재조합됨
- 순서 보장 및 재전송 없음 → 손실 가능

TCP
- 스트림 단위 프로토콜
- 애플리케이션이 보낸 메시지 단위가 보장되지 않음
	- recv 호출로 읽는 데이터는 TCP가 결정한 스트림 조각 단위
- 수신 측에서 여러 send() 호출 데이터가 하나로 합쳐지거나,
- 하나의 send()가 여러 recv() 호출로 쪼개져 도착할 수 있음
- 따라서 TCP를 사용할 경우 애플리케이션 레벨에서 __수신 버퍼를 재조합하여 원래 메시지 단위의 패킷__을 만들어야 함

## 3. ClientContext 개념
`ClientContext` 클래스는 각 클라이언트 연결에 대한 TCP 수신 버퍼를 관리하며,
패킷 단위로 데이터를 분리하기 전까지의 누적 데이터를 처리하는 역할을 수행한다.

- 목적: 클라이언트별 TCP 수신 버퍼 관리
- 책임:
  - 수신된 데이터를 누적 버퍼에 저장
  - 패킷 단위로 분리할 수 있는 구조 제공 (RingBuffer + PacketView)
  - Zero-copy 전략 유지
  - Buffer Release 관리 (작업 완료 후 반환)

## 4. 구조
- 멤버 변수
	- `RingBuffer m_buffer` : TCP 수신 누적 버퍼
	- `uint64_t m_sessionID` : 연결된 세션 ID (캐시)
	- `std::atomic<int16_t> m_workingCnt` : 버퍼 점유 중인 작업 수
	- `std::atomic<int16_t> m_pendingIOCnt` : Context의 수신 버퍼를 참조하는 pending RECV 수
	- `std::vector<std::pair<uint16_t, uint16_t>> m_releaseQ` : 버퍼 반환 큐
- Mutex 사용
	- RingBuffer 사용 부분 직렬화
	- 수신은 소켓당 1개씩 체이닝 되기 때문에 경합은 낮음.

## 5. 동작
IOCP와 NetHandler는 `IReceiveContext`로 수신 버퍼 확보·수신 처리·완료 통지를 요청한다. Overlapped의 `receiveContext`는 이 계약을 참조하며, 수신 완료까지 Context 재사용을 막는 기존 조건은 유지한다.

1. 수신 데이터는 `EnqueueRecvQ()` 호출로 누적
2. 패킷 분리가 완료되면 `PacketView`를 통해 외부로 전달
3. 처리 완료 후 `ReleaseBuffer()`로 RingBuffer 반환
4. 연결 종료 후 `ClientContextPool`에 반납한다. `workingCnt == 0`, `pendingIOCnt == 0`, 종료 통지 완료 조건을 모두 만족할 때만 flush에서 재사용한다.

### 수신 검증과 재사용 조건

- 헤더의 `length`는 wire 타입인 `uint32_t`로 유지한 채 공통 범위인 헤더 크기 이상·최대 4KB를 검사한다. 길이 0, 헤더보다 짧은 길이, 최대 길이 초과, 잘못된 magic·정의 범위 밖 opcode는 실패 처리한다.
- ClientContext는 공통 헤더 검증과 스트림 분리를 담당한다. opcode별 body 길이 표, 송신 방향 제한, flags 허용 목록과 가변 payload 검사를 이 계층에 추가하지 않는다.
- 정상적인 부분 수신은 다음 RECV를 기다린다. 성공한 파싱은 반드시 길이만큼 전진하므로, 잘못된 길이로 같은 입력을 반복 처리하지 않는다.
- 재접속을 위해 `InitSession()`할 때 sequence뿐 아니라 release index, release queue, 마지막 acquire/release 상태를 함께 초기화한다.
- PONG의 RTT는 Context mutex 아래에서 계산하고 mutex를 해제한 뒤 `IPongReceiver`로 통지한다. `SessionManager`가 계약을 구현하며, `Context → shard` 역순 잠금을 피하는 순서는 유지한다.
- 마지막 PacketView를 반납한 스레드가 종료 통지를 마치기 전까지 풀 재사용을 금지한다. 원자적 통지 상태를 사용해 종료 통지도 정확히 한 번 수행한다.
- 반납/종료 처리는 Context mutex 아래에서 완료한다. 풀의 `CanRecycle()`은 같은 mutex를 `try_lock`하여 아직 실행 중인 반납 스택을 건너뛰므로, 풀 mutex 아래에서 종료 통지를 기다리지 않는다.

### 송신 큐 접근

- IOCP는 `SessionManager::GetSendQueue()`로 소켓과 세션 ID가 일치하는 송신 큐를 조회하고, 큐의 `Enqueue()`·`Dequeue()`를 직접 호출한다.
- 조회 결과는 샤드 잠금을 함께 보유해 큐 접근 중 접속 종료·Context 재사용을 막는다. 큐 접근이 끝나면 잠금을 해제한 뒤 실제 송신을 요청한다.
- `SessionManager`와 `ClientContext`의 송신 enqueue·dequeue 전달 메서드는 제거했다.

## 6. 설계 결정 및 트레이드오프
- 포인터로 외부에서 사용하도록 설계
  - ContextPool의 flush 정책이 PacketView 참조, pending RECV 참조, 종료 통지 상태를 모두 확인한 뒤 재사용
- Session 상태와 직접 연관시키지 않음
  - Session 관련 상태는 `SessionManager` 및 `SessionState`에서 관리

## 7. 참고
- [PacketView.h](../../../NetLibrary/PacketView.h)
- [SessionManager.h](../../../NetLibrary/SessionManager.h)
- [RingBuffer.h](../../../NetLibrary/RingBuffer.h)

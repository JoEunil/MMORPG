# ClientContext

## 1. 개요
**요약.** TCP 스트림으로 받은 데이터를 누적해 패킷 단위로 나누고, 처리가 끝난 버퍼 조각을 반환하는 수신 Context의 구조다.  
**현재 상태.** `ClientContext`는 RingBuffer로 수신 데이터를 누적하고 공통 헤더 검증과 스트림 분리만 맡는다. 세션 상태는 `SessionManager`가 관리하며, 사용 중인 작업·pending RECV가 모두 끝나고 종료 통지가 완료돼야 `ClientContextPool`에서 재사용한다.  

## 2. 필요한 이유
TCP는 메시지 경계가 없는 스트림이라, 여러 send()가 한 번에 도착하거나 한 send()가 여러 recv()로 나뉘어 도착할 수 있다. 그래서 수신 데이터를 누적해 원래 패킷 단위로 다시 나눠야 한다.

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
	- `uint64_t m_sessionID` : 연결된 세션 ID
	- `std::atomic<int16_t> m_workingCnt` : 버퍼를 점유 중인 작업 수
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

### 수신 검증

- 공통 헤더의 magic, opcode 범위, 길이(헤더 크기 이상, 최대 4KB)를 검사하고, 하나라도 벗어나면 실패 처리한다. opcode별 body 검사는 이 계층에서 하지 않는다.
- 패킷이 아직 다 도착하지 않았으면 다음 RECV를 기다린다.

### 재사용 조건

- 마지막 PacketView를 반납한 스레드가 종료 통지를 마치기 전에는 풀에서 재사용하지 않는다. 종료 통지는 한 번만 수행한다.
- 재접속 시 `InitSession()`에서 sequence와 버퍼 반환 상태를 함께 초기화한다.

### 송신 큐 접근

- IOCP는 `SessionManager::GetSendQueue()`로 소켓과 세션 ID가 일치하는 송신 큐를 조회하고, 반환된 `SendQueue::Access`로 `Enqueue()`·`TakeNext()`·`Complete()`를 호출한다.
- 샤드 잠금은 조회에만 쓴다. `SendQueue::Access`는 세션별 송신 큐 잠금을 보유하고, 큐가 그 세션의 것일 때만 만들어진다. 그래서 Context가 재사용된 뒤 도착한 이전 세션의 송신 요청과 완료 통지는 버려진다.
- 큐 접근이 끝나면 잠금을 해제한 뒤 `SessionSocket`에 실제 송신을 요청한다.
- 송신 I/O는 Context의 버퍼가 아니라 Overlapped가 보유한 패킷을 커널에 넘긴다. 그래서 재사용 조건은 수신 I/O(`pendingIOCnt`)만 기다린다.

## 6. 참고
- [ClientContext.PacketView.ixx](../../NetLibrary/ClientContext/ClientContext.PacketView.ixx)
- [Session.ixx](../../NetLibrary/Session/Session.ixx)
- [ClientContext.RingBuffer.ixx](../../NetLibrary/ClientContext/ClientContext.RingBuffer.ixx)

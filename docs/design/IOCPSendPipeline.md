# IOCP Send Pipeline

## 1. 개요
여러 스레드에서 들어오는 송신 요청은 세션별 `SendQueue`에 넣는다. 한 번에 한 스레드만 큐 순서대로 `WSASend`를 호출하고, 진행 중인 송신은 세션당 최대 8개(`MAX_IN_FLIGHT_SENDS`)로 제한한다. 큐에 쌓인 요청은 최대 8개(`MAX_SEND_BATCH`)씩 묶어 `WSASend` 한 번으로 보낸다.

큐가 가득 차면 경고를 남기고, 스냅샷과 채팅 같은 공유 패킷은 버린다. 단일 대상 응답은 클라이언트 상태를 바꾸므로 버리지 않고 연결을 끊는다. 부분 완료가 발생하면 연결을 끊는다. 제로 카피 송신(`ZERO_COPY_SEND`)을 사용하면 접속 소켓의 `SO_SNDBUF`를 0으로 설정한다.

## 2. 목적
![IOCP 송신 처리 흐름](../../images/IOCPSend.png)

다음과 같은 요구사항을 충족해야 한다.  

1. __Chunk 패킷 처리__  
AOI 처리에서는 Cell 단위로 패킷을 생성한다. 클라이언트마다 패킷을 따로 처리하면 비효율적이므로, Cell 단위 Chunk 패킷을 묶어 WSASend로 한꺼번에 보낼 수 있는 구조가 필요하다.  

2. __WSASend 호출 순서 보장__  
수신은 완료 통지를 받을 때마다 다음 `WSARecv` 하나를 등록한다. 송신 요청은 여러 스레드에서 들어올 수 있다.
같은 소켓에 등록한 overlapped 송신은 등록한 순서대로 스트림에 들어가지만, 여러 스레드가 동시에 WSASend를 호출하면 그 순서가 정해지지 않는다.  
송신 요청을 세션별 큐로 관리하고, 송신 담당 스레드 하나만 큐 순서대로 WSASend를 호출해야 한다.
```
"WSASend should not be called on the same stream-oriented socket concurrently from different threads, 
because some Winsock providers may split a large send request into multiple transmissions, 
and this may lead to unintended data interleaving from multiple concurrent send requests on the same stream-oriented socket."
- MSDN WSASend 문서
```
이 제약은 WSASend **호출**을 직렬화하라는 것이고, 진행 중인 송신 수를 제한하지는 않는다. 호출만 직렬화하면 앞 송신의 완료를 기다리지 않고 여러 송신을 이어서 등록해도 등록 순서대로 전송된다.  
초기 구현은 완료 통지를 받은 뒤에 다음 송신을 등록하는 방식으로 세션당 진행 중인 송신을 1개로 두었다. 이후 호출 직렬화는 유지하면서 진행 중인 송신을 `MAX_IN_FLIGHT_SENDS`개까지 허용하도록 확장했다.


3. __부분 완료 처리__  
요청한 크기보다 적게 처리되고 반환되는 Partial Send는 논블로킹 송신의 정상 동작이다. Linux의 논블로킹 `send`뿐 아니라 Windows에서도 Overlapped I/O 없이 논블로킹 소켓으로 `WSASend`를 호출하면 송신 버퍼가 찰 때 정상적으로 발생하며, 호출자가 남은 바이트를 이어 보내야 한다.  
Overlapped WSASend는 송신 버퍼가 가득 차면 요청을 보류했다가 전부 처리한 뒤 완료한다. 따라서 Overlapped 송신의 부분 완료는 정상 흐름이 아니라 연결 오류나 자원 고갈 같은 비정상 상황에서만 발생한다. 그 시점에는 뒤 송신이 이미 등록돼 있어 남은 바이트를 이어 보내면 스트림이 섞이므로, 부분 완료는 연결 종료로 처리한다.

## 3. 구현
### 3.1 Chunk 단위 일괄 처리
`SendDataChunks`는 헤더 패킷과 Chunk 목록을 송신 요청(`SendItem`) 하나로 만들어 큐에 넣는다. Chunk 목록은 Broadcast 워커가 Cell마다 한 번 만들고, 같은 Cell의 수신자들이 `shared_ptr`로 함께 쓴다. 세션마다 목록을 복사하지 않는다.

Chunk가 몇 개든 송신 요청 하나는 큐 슬롯 하나를 차지한다. Chunk는 `WSASend`를 걸 때 WSABUF 배열로 펼친다.

### 3.2 묶어 보내기와 Overlapped 수
큐에는 송신 요청만 담고, Overlapped는 `WSASend`를 걸 때 풀에서 받는다. 송신 담당은 Overlapped 하나를 받은 뒤 큐에 쌓인 요청을 `MAX_SEND_BATCH`개까지 꺼내, 각 요청의 버퍼를 WSABUF 배열로 이어 붙여 한 번에 보낸다. 꺼낸 요청은 완료될 때까지 Overlapped가 소유한다.

- **호출 수.** 한 틱에 같은 세션으로 가는 캐릭터·몬스터·Action 스냅샷이 큐에 함께 쌓여 있으면 `WSASend` 한 번으로 나간다. 패킷 형식은 바뀌지 않으므로 클라이언트는 같은 바이트 스트림을 받는다.
- **Overlapped 수.** Overlapped는 진행 중인 송신에만 쓰이므로 세션당 최대 `MAX_IN_FLIGHT_SENDS`개다. 이전에는 큐에서 기다리는 요청도 Overlapped를 하나씩 차지했다.
- **풀 고갈.** 보낼 때 Overlapped를 받지 못하면 송신 담당을 놓는다. 진행 중인 송신이 있으면 그 완료가 다시 담당을 잡아 이어 보낸다. 진행 중인 송신이 없으면 큐를 다시 비울 계기가 없으므로 연결을 끊는다.

### 3.3 Send Queue와 송신 담당
`SessionManager`는 소켓과 세션 ID로 세션을 찾을 때만 shard 잠금을 잡는다. 큐 접수와 다음 항목 선택은 세션별 송신 큐 잠금 안에서 수행하고, 실제 송신은 그 잠금을 놓은 뒤 `SessionSocket`에 요청한다. 다른 세션끼리는 잠금을 공유하지 않는다.

- `SendQueue::Lock(sessionID)`는 큐가 지금 그 세션의 것일 때만 접근 객체(`SendQueue::Access`)를 반환한다. Context가 다른 세션에 재사용된 뒤 도착한 이전 세션의 송신 요청과 완료 통지는 여기서 버려진다.
- `SessionSocket`은 소켓 핸들과 현재 세션 ID를 소유하고, `WSASend`·`WSARecv` 제출과 소켓 닫기를 자기 잠금으로 직렬화한다. 세션 ID가 맞고 소켓이 열려 있을 때만 제출하므로, 이미 닫힌 소켓이나 그 핸들 값을 재사용한 새 연결에는 송신이 걸리지 않는다.

[SendQueue](../../NetLibrary/ClientContext/ClientContext.SendQueue.ixx)는 진행 중인 송신 수와 송신 담당 여부를 함께 관리한다.
- `Enqueue`: 큐에 넣을 공간이 없으면 `QueueFull`을 반환한다. 등록에 성공하면 송신 담당이 없고 진행 중인 송신에 여유가 있을 때 호출자가 담당이 된다(`Ready`). 그 외에는 `Queued`를 반환한다.
- `TakeBatch`: 담당자만 호출한다. 빈 슬롯이 있으면 큐 앞에서 `MAX_SEND_BATCH`개까지 꺼내고, 큐가 비었거나 슬롯이 모두 차면 담당을 놓는다.
- `ReleasePosting`: Overlapped를 받지 못했을 때 담당을 놓는다. 진행 중인 송신이 없으면 `false`를 돌려준다.
- `Complete`: 완료 통지가 슬롯 하나를 비운다. 담당자가 없고 대기 항목이 있으면 완료를 처리한 스레드가 담당이 된다.

WSASend는 담당자만 호출하므로 등록 순서가 큐 순서와 같다. 송신 큐 잠금을 놓은 뒤 WSASend를 호출해도, 담당자가 세션마다 하나뿐이라 순서가 섞이지 않는다. 아래는 [IOCP_Send.cpp](../../NetLibrary/IOCP/IOCP_Send.cpp)의 핵심 경로다.

```cpp
void IOCP::HandleSendCompletion(STOverlappedEx* work, DWORD bytesTransferred) {
    const SOCKET sock = work->clientSocket;
    const uint64_t sessionID = work->sessionID;
    if (static_cast<int>(bytesTransferred) < work->totalBytes) {
        // log
        overlappedExPool.Return(work);
        CleanUpSocket(sock, sessionID);
        return;
    }
    overlappedExPool.Return(work);
    bool posting = false;
    bool closeReady = false;
    {
        SendQueue::Access target = sessionManager.GetSendQueue(sock, sessionID);
        if (target)
            posting = target.Complete(closeReady);
    }
    if (posting)
        DrainSendQueue(sock, sessionID);
    else if (closeReady)
        CleanUpSocket(sock, sessionID);
}

void IOCP::DrainSendQueue(SOCKET sock, uint64_t sessionID) {
    const std::optional<SessionRef> session = sessionManager.FindSession(sock, sessionID);
    if (!session)
        return;
    while (true) {
        STOverlappedEx* work = overlappedExPool.Acquire();
        bool taken = false, closeReady = false, stalled = false;
        {
            SendQueue::Access queue = session->context.LockSendQueue(sessionID);
            if (!queue) { /* work 반납 */ return; }
            if (work)
                taken = queue.TakeBatch(work->sendItems, closeReady);
            else
                stalled = !queue.ReleasePosting();
        }
        if (!work) {
            if (stalled)
                CleanUpSocket(sock, sessionID); // 다시 깨울 완료 통지가 없다
            return;
        }
        if (!taken) {
            overlappedExPool.Return(work);
            if (closeReady)
                CleanUpSocket(sock, sessionID);
            return;
        }
        for (const auto& item : work->sendItems)
            item.AppendBuffers(work->wsaBuf);
        const SocketPostResult result = BeginSend(session->socket, work); // 송신 큐 잠금 밖에서 WSASend
        if (result == SocketPostResult::Posted)
            continue;
        if (result == SocketPostResult::Failed)
            CleanUpSocket(sock, sessionID);
        return;
    }
}
```

`PostSend`는 `Enqueue` 결과가 `Ready`일 때 같은 `DrainSendQueue`를 호출한다. `closeReady`는 `CloseAfterSend`로 닫기를 요청한 세션의 남은 송신이 모두 끝났다는 뜻이다.

### 3.4 부분 완료와 연결 종료
`BeginSend`는 WSABUF 길이의 합을 `totalBytes`에 기록한다. 완료 통지의 transferred bytes가 이보다 작으면 남은 바이트를 이어 보내지 않고 경고를 남긴 뒤 연결을 정리한다.

`SessionSocket::Send`의 결과에 따라 송신 담당 루프를 멈춘다.
- `Failed`: WSASend가 즉시 실패했다. 연결을 정리한다.
- `Closed`: 소켓이 이미 닫혔거나 다른 세션에 재사용됐다. 연결 정리는 이미 진행 중이므로 루프만 멈춘다.

### 3.5 제로 카피와 송신 슬롯 수
기본 송신 버퍼에서는 WSASend가 유저 버퍼를 커널 송신 버퍼로 복사하고, 복사가 끝나면 완료를 통지한다. Chunk를 여러 세션이 공유해도 커널 복사는 수신자 수만큼 발생한다.  
`HandleAcceptCompletion`은 `ZERO_COPY_SEND`가 켜져 있으면 접속 소켓의 `SO_SNDBUF`를 0으로 설정한다. 이때 커널은 송신 데이터를 복사하지 않고 유저 버퍼 페이지를 고정한 채 그 버퍼에서 직접 전송한다. 설정에 실패하면 경고를 남기고 기본 버퍼로 동작한다.

제로 카피에서는 다음이 달라진다.
- 완료가 데이터를 실제로 전송한 뒤(대개 상대 ACK 이후)에 온다. 송신을 하나만 등록하면 송신마다 왕복 지연만큼 멈추므로, 소켓당 최대 8개(`MAX_IN_FLIGHT_SENDS`)를 등록해 그 공백을 메운다. 값은 RTT를 고려한 시작값이며, 실제 네트워크에서 `send queue full`과 풀 사용량을 보고 조정한다. 제한을 없애면 큐가 차지 않아 백프레셔가 사라지고 느린 세션이 공유 풀을 고갈시킬 수 있으므로 상한은 유지한다.
- 패킷 버퍼와 Overlapped를 완료까지 붙잡는 시간이 길어져 Packet·Overlapped 풀 사용량이 늘어난다. 묶어 보낸 버퍼도 모두 완료까지 고정되므로 `MAX_SEND_BATCH`로 한 번에 묶는 양을 제한한다.
- 송신마다 페이지 고정 비용이 들기 때문에 작은 패킷에서는 복사를 없앤 이득이 작을 수 있다.

loopback 시험에서는 ACK가 즉시 돌아오므로 완료 지연이 드러나지 않는다. 효과와 풀 사용량은 실제 네트워크 조건에서 기본 버퍼(`ZERO_COPY_SEND = false`)와 비교해 확인해야 한다.

## 4. 참고
커밋
- [partial send 처리](https://github.com/JoEunil/MMORPG/commit/8a2caf6204181bf8e88b869c94e3610f21a9b309)
- [송신큐](https://github.com/JoEunil/MMORPG/commit/43ce6a908d53a8765d73030f7a349686bc5a0102)

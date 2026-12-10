# IOCP Send Pipeline

## 1. 개요
**요약.** 여러 스레드에서 발생하는 송신 요청을 세션별 Send Queue로 직렬화하고, Cell Chunk를 묶어 보내는 IOCP 송신 구조다.  
**현재 상태.** 세션마다 `SendQueue`가 진행 중인 WSASend를 최대 8개(`MAX_IN_FLIGHT_SENDS`)로 제한하고, 송신 담당 스레드 하나만 큐 순서대로 WSASend를 호출한다. 부분 완료는 연결을 끊는다. 큐가 가득 차면 경고를 남기고 해당 패킷을 버린다. 접속 소켓은 `SO_SNDBUF`를 0으로 설정해 제로 카피로 송신한다(`ZERO_COPY_SEND`).  

IOCP 환경에서 Send 처리는 Recv와 달리 여러 스레드에서 동시에 발생할 수 있다. 이를 해결하기 위해 Send Queue 기반의 파이프라인을 설계하였다.  
또한 AOI Cell 단위로 생성되는 대량의 패킷을 효율적으로 처리해야 하는 요구사항이 존재한다.  

## 2. 목적
![이미지 로드 실패](../../../images/IOCPSend.png)
>IOCP Send 처리 흐름

다음과 같은 요구사항을 충족해야 한다.  

1. __Chunk 패킷 처리__  
AOI 처리에서 Cell 단위로 패킷을 생성한다. 클라이언트별로 개별 패킷을 처리하기에는 비효율적이기 때문에,  
Cell 단위 Chunk 패킷을 묶어 WSASend를 일괄 처리할 수 있는 구조가 필요하다.  

2. __WSASend 호출 순서 보장__  
Recv는 Completion 시 다음 WSARecv를 Chaining하기 때문에 한 번에 하나씩만 호출되는 구조이다.  
반면 Send는 여러 스레드에서 동시에 발생할 수 있다.  
같은 소켓에 등록한 overlapped 송신은 등록한 순서대로 스트림에 들어가지만, 여러 스레드가 동시에 WSASend를 호출하면 그 순서가 정해지지 않는다.  
송신 큐를 Overlapped 구조체로 관리하고, 송신 담당 스레드 하나만 큐 순서대로 WSASend를 호출해야 한다.
```
"WSASend should not be called on the same stream-oriented socket concurrently from different threads, 
because some Winsock providers may split a large send request into multiple transmissions, 
and this may lead to unintended data interleaving from multiple concurrent send requests on the same stream-oriented socket."
- MSDN WSASend 문서
```
이 문장은 서로 다른 스레드가 같은 소켓에 WSASend를 **동시에 호출**하는 것을 금지한다. 진행 중인 송신을 하나로 제한하라는 뜻은 아니다. 호출 시점만 직렬화하면 여러 송신을 동시에 등록해도 등록 순서대로 전송된다.  
초기 구현은 이 문장을 진행 중인 송신을 하나로 제한하라는 뜻으로 해석해 세션당 송신을 1개로 제한했다.


3. __부분 완료 처리__  
요청한 크기보다 적게 처리되고 반환되는 Partial Send는 논블로킹 송신의 정상 동작이다. Linux의 논블로킹 `send`뿐 아니라 Windows에서도 Overlapped I/O 없이 논블로킹 소켓으로 `WSASend`를 호출하면 송신 버퍼가 찰 때 정상적으로 발생하며, 호출자가 남은 바이트를 이어 보내야 한다.  
Overlapped WSASend는 송신 버퍼가 가득 차면 요청을 보류했다가 전부 처리한 뒤 완료한다. 따라서 Overlapped 송신의 부분 완료는 정상 흐름이 아니라 연결 오류나 자원 고갈 같은 비정상 상황에서만 발생한다. 그 시점에는 뒤 송신이 이미 등록돼 있어 남은 바이트를 이어 보내면 스트림이 섞이므로, 부분 완료는 연결 종료로 처리한다.

## 3. 구현
### 3.1 Chunk 단위 일괄 처리
`SendDataChunks`는 헤더 패킷과 Cell 패킷 chunk의 버퍼를 하나의 Overlapped에 보관한 뒤 `PostSend`로 전달한다. 최초 송신은 이 버퍼들을 한 번의 WSASend에 묶는다.

### 3.2 Send Queue와 송신 담당
`GetSendQueue(socket, sessionID)`는 현재 세션인지 검증하고, 접근 객체가 살아있는 범위 동안 세션 락을 유지한다. 큐 접수와 다음 항목 선택은 이 범위 안에서 수행하고, 실제 송신은 락을 놓은 뒤 시작한다.

[SendQueue](../../../NetLibrary/ClientContext/ClientContext.SendQueue.ixx)는 진행 중인 송신 수와 송신 담당 여부를 함께 관리한다.
- `Enqueue`: 항상 큐에 넣는다. 담당자가 없고 빈 슬롯이 있으면 호출자가 송신 담당이 된다(`Ready`).
- `TakeNext`: 담당자만 호출한다. 빈 슬롯이 있으면 큐 앞 항목을 꺼내고, 큐가 비었거나 슬롯이 모두 차면 담당을 놓는다.
- `Complete`: 완료 통지가 슬롯 하나를 비운다. 담당자가 없고 대기 항목이 있으면 완료 스레드가 담당이 된다.

WSASend는 담당자만 호출하므로 등록 순서가 큐 순서와 같다. 아래는 [IOCP_Send.cpp](../../../NetLibrary/IOCP/IOCP_Send.cpp)의 핵심 경로다.

```cpp
void IOCP::HandleSendCompletion(STOverlappedEx* work, DWORD bytesTransferred) {
    const SOCKET sock = work->clientSocket;
    const uint64_t sessionID = work->sessionID;
    if (static_cast<int>(bytesTransferred) < work->totalBytes) {
        // log
        overlappedExPool->Return(work);
        CleanUpSocket(sock, sessionID);
        return;
    }
    overlappedExPool->Return(work);
    bool posting = false;
    {
        SendQueueAccess target = sessionManager->GetSendQueue(sock, sessionID);
        if (target.queue)
            posting = target.queue->Complete();
    }
    if (posting)
        DrainSendQueue(sock, sessionID);
}

void IOCP::DrainSendQueue(SOCKET sock, uint64_t sessionID) {
    while (true) {
        std::optional<STOverlappedEx*> next;
        {
            SendQueueAccess target = sessionManager->GetSendQueue(sock, sessionID);
            if (target.queue)
                next = target.queue->TakeNext();
        }
        if (!next || !BeginSend(*next))
            return;
    }
}
```

`PostSend`는 `Enqueue` 결과가 `Ready`일 때 같은 `DrainSendQueue`를 호출한다.

### 3.3 부분 완료와 연결 종료
`BeginSend`는 WSABUF 길이의 합을 `totalBytes`에 기록한다. 완료 통지의 transferred bytes가 이보다 작으면 남은 바이트를 이어 보내지 않고 경고를 남긴 뒤 연결을 정리한다. WSASend가 즉시 실패한 경우에도 연결을 정리하고 송신 담당 루프를 멈춘다.

### 3.4 제로 카피와 송신 슬롯 수
기본 송신 버퍼에서는 WSASend가 유저 버퍼를 커널 송신 버퍼로 복사하고, 복사가 끝나면 완료를 통지한다. Chunk를 여러 세션이 공유해도 커널 복사는 수신자 수만큼 발생한다.  
`HandleAcceptCompletion`은 `ZERO_COPY_SEND`가 켜져 있으면 접속 소켓의 `SO_SNDBUF`를 0으로 설정한다. 이때 커널은 송신 데이터를 복사하지 않고 유저 버퍼 페이지를 고정한 채 그 버퍼에서 직접 전송한다. 설정에 실패하면 경고를 남기고 기본 버퍼로 동작한다.

제로 카피에서는 다음이 달라진다.
- 완료가 데이터를 실제로 전송한 뒤(대개 상대 ACK 이후)에 온다. 송신을 하나만 등록하면 송신마다 왕복 지연만큼 멈추므로, 소켓당 최대 8개(`MAX_IN_FLIGHT_SENDS`)를 등록해 그 공백을 메운다. 값은 RTT를 고려한 시작값이며, 실제 네트워크에서 `send queue full`과 풀 사용량을 보고 조정한다. 제한을 없애면 큐가 차지 않아 백프레셔가 사라지고 느린 세션이 공유 풀을 고갈시킬 수 있으므로 상한은 유지한다.
- 패킷 버퍼와 Overlapped를 완료까지 붙잡는 시간이 길어져 Packet·Overlapped 풀 사용량이 늘어난다.
- 송신마다 페이지 고정 비용이 들기 때문에 작은 패킷에서는 복사를 없앤 이득이 작을 수 있다.

loopback 시험은 ACK가 즉시 돌아와 완료 지연이 드러나지 않는다. 효과와 풀 사용량은 실제 네트워크 조건에서 기본 버퍼(`ZERO_COPY_SEND = false`)와 비교해 확인해야 한다.

## 4. 참고
커밋
- [partial send 처리](https://github.com/JoEunil/MMORPG/commit/8a2caf6204181bf8e88b869c94e3610f21a9b309)
- [송신큐](https://github.com/JoEunil/MMORPG/commit/43ce6a908d53a8765d73030f7a349686bc5a0102)

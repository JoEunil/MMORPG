# IOCP Send Pipeline

## 1. 개요
**요약.** 여러 스레드에서 발생하는 송신 요청을 세션별 Send Queue로 직렬화하고, Cell Chunk를 묶어 보내며, 부분 송신을 이어서 처리하는 IOCP 송신 구조다.  
**현재 상태.** 세션마다 `SendQueue`가 진행 중인 WSASend를 하나로 제한하고, 완료 통지에서 남은 바이트를 이어 보내거나 다음 항목을 꺼내 송신한다. 큐가 가득 차면 경고를 남기고 해당 패킷을 버린다.  

IOCP 환경에서 Send 처리는 Recv와 달리 여러 스레드에서 동시에 발생할 수 있다. 이를 해결하기 위해 Send Queue 기반의 파이프라인을 설계하였다.  
또한 AOI Cell 단위로 생성되는 대량의 패킷을 효율적으로 처리해야 하는 요구사항이 존재한다.  

## 2. 목적
![이미지 로드 실패](../../../images/IOCPSend.png)
>IOCP Send 처리 흐름

다음과 같은 요구사항을 충족해야 한다.  

1. __Chunk 패킷 처리__  
AOI 처리에서 Cell 단위로 패킷을 생성한다. 클라이언트별로 개별 패킷을 처리하기에는 비효율적이기 때문에,  
Cell 단위 Chunk 패킷을 묶어 WSASend를 일괄 처리할 수 있는 구조가 필요하다.  

2. __WSASend 중복 방지__  
Recv는 Completion 시 다음 WSARecv를 Chaining하기 때문에 한 번에 하나씩만 호출되는 구조이다.  
반면 Send는 여러 스레드에서 동시에 발생할 수 있다.  
송신 큐를 Overlapped 구조체로 관리하여 클라이언트별 동시 Overlapped 등록 수를 1개로 제한해야 한다.
```
"WSASend should not be called on the same stream-oriented socket concurrently from different threads, 
because some Winsock providers may split a large send request into multiple transmissions, 
and this may lead to unintended data interleaving from multiple concurrent send requests on the same stream-oriented socket."
- MSDN WSASend 문서
```


3. __Partial Send 처리__  
WSASend는 데이터를 직접 전송하는 것이 아니라 커널 TCP 송신 버퍼에 적재한다.  
송신 버퍼가 가득 찬 경우 요청한 크기보다 적은 바이트만 적재되며,  
1. Completion에서 transferred bytes를 확인하여 미전송 데이터를 재전송 처리해야 한다.

## 3. 구현
### 3.1 Chunk 단위 일괄 처리
`SendDataChunks`는 헤더 패킷과 Cell 패킷 chunk의 버퍼를 하나의 Overlapped에 보관한 뒤 `PostSend`로 전달한다. 최초 송신은 이 버퍼들을 한 번의 WSASend에 묶는다.

### 3.2 Send Queue와 WSASend 중복 방지
`GetSendQueue(socket, sessionID)`는 현재 세션인지 검증하고, 접근 객체가 살아있는 범위 동안 세션 락을 유지한다. 큐 접수와 다음 항목 선택은 이 범위 안에서 수행하고, 실제 송신은 락을 놓은 뒤 시작한다. 아래는 [IOCP_Send.cpp](../../../NetLibrary/IOCP_Send.cpp)의 핵심 경로다.

```cpp
void IOCP::PostSend(STOverlappedEx* work, uint64_t sessionID) {
    EnqueueSendResult status = EnqueueSendResult::Failed;
    {
        SendQueueAccess target = sessionManager->GetSendQueue(work->clientSocket, sessionID);
        if (target.queue)
            status = target.queue->Enqueue(work);
    }
    if (status == EnqueueSendResult::Ready) {
        BeginSend(work);
    } else if (status == EnqueueSendResult::Failed) {
        overlappedExPool->Return(work);
    } else if (status == EnqueueSendResult::QueueFull) {
        Core::errorLogger->LogWarn("iocp", "send queue full, packet dropped", {{"session", sessionID}});
        overlappedExPool->Return(work);
    }
}

void IOCP::HandleSendCompletion(STOverlappedEx* work, DWORD bytesTransferred) {
    work->sentBytes += bytesTransferred;
    if (work->sentBytes < work->totalBytes) {
        ContinueSend(work);
        return;
    }
    STOverlappedEx* next = nullptr;
    {
        SendQueueAccess target = sessionManager->GetSendQueue(work->clientSocket, work->sessionID);
        if (target.queue)
            next = target.queue->Dequeue();
    }
    if (next)
        BeginSend(next);
    overlappedExPool->Return(work);
}
```

### 3.3 Partial Send 재전송
`BeginSend`는 최초 송신에서만 `sentBytes`를 0으로 초기화하고 전체 버퍼를 `originalBufs`에 보관하여 `totalBytes`를 계산한다. Completion에서 아직 미전송 바이트가 있으면 다음 큐 항목을 꺼내지 않고 `ContinueSend`를 호출한다. `ContinueSend`는 누적 `sentBytes`만큼 원본 버퍼를 건너뛰어 남은 구간을 다시 WSASend에 넘긴다.

## 4. 참고
커밋
- [partial send 처리](https://github.com/JoEunil/MMORPG/commit/8a2caf6204181bf8e88b869c94e3610f21a9b309)
- [송신큐](https://github.com/JoEunil/MMORPG/commit/43ce6a908d53a8765d73030f7a349686bc5a0102)

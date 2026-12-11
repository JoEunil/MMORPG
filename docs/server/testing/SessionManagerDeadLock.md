# SessionManager DeadLock Debug

## 1. 개요
**요약.** SpinLock을 잡은 상태에서 같은 락을 다시 잡아 접속이 멈춘 데드락을 찾고, 내부 작업을 NetHandler로 옮겨 해결한 기록이다.  
**현재 상태.** 2026년 1월 당시 코드 기준의 기록이다. 당시 StateManager는 현재 `SessionManager`와 `ZoneEventRouter`로 나뉘었다.  

[데드락 해결 및 SessionManager 수정#14](https://github.com/JoEunil/MMORPG/pull/14) 
PR에서 해결한 문제에 대해 설명하는 문서이다.
## 2. 문제 상황
![이미지 로드 실패](../../../images/SessionManagerDeadLock1.png)
> 접속 중단 된 화면  

첫번쨰 접속 유저는 로그인 이후 먹통이 되는 현상이 발생했다.
두번째 유저 부터는 정상적으로 동작했다.

## 3. 원인 분석
![이미지 로드 실패](../../../images/SessionManagerDeadLock2.png)
> DeadLock이 발생한 스레드  

- 디버그 모드에서 Ping 루프가 SpinLock을 획득하지 못하고 멈춤
- 다른 스레드에서 이미 SpinLock을 잡고 있음 (위 이미지)
- SessionManager 내부에서 호출 스택 상 SpinLock을 잡은 상태로 GetContext를 호출하며 데드락 발생
- 정상 동작한 유저는 샤드가 겹치지 않아서 문제가 발생하지 않음, Ping 루프는 이미 데드락 상태

## 4. 해결
GetContext를 통해 Context 포인터를 얻은 후, NetHandler에서 처리하도록 변경
이렇게 하면 Context 내부 작업에서 SpinLock 중첩이 발생하지 않음
```cpp
void OnRecv(SOCKET sock, uint8_t* buf, uint16_t len) const {
    ...
    auto ctx = sessionManager->GetContext(sock);
    ctx->EnqueueRecvQ(buf, len);
}
```

## 5. Note
- ClientContext의 설계 의도를 놓치고, StateManager(현재 `SessionManager`) 안에서 처리하도록 한 것이 문제였다.

## 6. 참고
- 해당 PR: [데드락 해결 및 SessionManager 수정#14](https://github.com/JoEunil/MMORPG/pull/14)   
- [Session.ixx](../../../NetLibrary/Session/Session.ixx)  
- [ClientContext.ixx](../../../NetLibrary/ClientContext/ClientContext.ixx)  

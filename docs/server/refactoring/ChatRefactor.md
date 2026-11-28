# 채팅 기능 리팩터링

## 1. 개요
**요약.** Zone 스레드에서 처리하던 채팅을 전용 Chat 워커로 분리한 리팩터링 기록이다.  
**현재 상태.** 당시 구현 기준의 기록이다. 현재 정책은 [채팅과 DB 작업의 실행 경계](../design/DesignDecisions.md#25-채팅과-db-작업의-실행-경계)와 [작업 큐 정책](../design/WorkQueue.md)을 따른다.

## 2. 문제상황
초기 설계에서는 Zone 단위 채팅만을 고려하여, Zone 내부 ID 관리와 채팅 처리를 하나로 묶어 Zone Thread에서 처리하였다.    
이 구조는 구현이 단순하다는 장점은 있었으나, 다음과 같은 문제가 있었다.  
- Zone Thread에 채팅 로직으로 인한 불필요한 부하가 추가됨
- Global 채팅, Whisper 채팅 등 채팅 기능 확장이 어려움  

## 3. 수정사항
__구조 변경__  
채팅 처리를 Zone Thread에서 분리하고, 전용 Chat Thread를 두는 구조로 리팩터링하였다.
- 모든 채팅 대상은 ChatID를 기준으로 식별하며, Session과 매핑하여 관리
- Session 관리가 일부 중복되지만, Session의 생명주기와 ChatID의 생명주기를 일치시키는 방향으로 설계
	- SessionManager의 처리 결과(Zone Change, Disconnect)를 이벤트로 전달받아 반영  
	
__처리 방식__  
채팅 전송, Session 추가/제거, Zone 이동과 같은 처리를 하나의 이벤트 구조체로 통합 
- 외부 호출자에 의한 lock이 발생하지 않도록 하였다.

## 4. 설계 결정 및 트레이드오프
- Producer의 push가 큐 full로 실패한 경우 재시도(back-off)하지 않음
	- 큐가 가득 찬 경우 채팅 이벤트는 드롭
	- Back-pressure 상황에서 재시도로 인한 CPU 소모가 채팅 유실보다 더 치명적이라고 판단
- World / Zone 채팅은 Batch 처리를 적용
	- 15ms tick마다 최대 100개의 이벤트를 모아 패킷 전송
	- Batch를 가득 채우면 대기하지 않고 다음 Batch를 처리해 backlog를 해소
	- 짧은 batching latency가 추가되지만, Global / Zone 채팅의 fan-out 비용을 줄이는 편이 효과적이라고 판단  

## 5. 시연
 ![이미지 로드 실패](../../../images/ChatWhisper.gif)
> Whisper 채팅  
UI 복잡도를 줄이기 위해 Whisper 창을 하나로 통합하였다.  
채팅 메시지를 클릭하면 해당 대상을 Whisper 타겟으로 설정하여 메시지를 전송할 수 있다.

## 6. 참고
- 관련 PR: [채팅 기능 리팩터링 #11](https://github.com/JoEunil/MMORPG/pull/11)
- [ChatThreadPool](../../../CoreLib/NonSimulation/ChatThreadPool.cpp)

# 구조화 로그와 모니터링

## 1. 개요
**요약.** 문자열 로그를 key-value 구조로 바꾸고, 그 로그로 TPS·접속자 수·지연 시간 같은 성능 지표를 수집해 Grafana로 보는 구성이다.  
**현재 상태.** 서버 내부 수집기가 지표를 로그 파일로 남기고, Promtail → Loki → Grafana 경로로 조회한다.

## 2. 목적
구조화 로그를 활용하여 TPS, 접속자 수, 지연 시간 등 핵심 성능 지표를 실시간으로 추적하고,
그 데이터를 통해 적절한 자원 할당과 병목 구간 파악을 수행하여 안정적인 서버 운영을 가능하게 한다.

- 에러 로그와 같은 일반 로그가 아닌, 서버 성능 지표 자체를 위한 별도의 로그를 대상으로 한다.
- 일반 로그도 같은 구조화 형식으로 남겨 디버깅에 쓴다. 멀티스레드 동작, Cell/Zone 단위 공간 분리, 몬스터 AI 때문에 문자열 로그로는 원인을 추적하기 어려웠다.

## 3. 구조화 로그
__사용 툴 및 라이브러리__  
- Grafana : 로그 시각화 대시보드
- Loki : 로그 저장소
- spdlog : 고성능 C++ 로깅 라이브러리
- nlohmann::json : JSON 직렬화/역직렬화

__Json 로그 포맷 생성 코드__  
```cpp
size_t thread_id = std::hash<std::thread::id>{}(std::this_thread::get_id());
auto ts = std::chrono::duration_cast<std::chrono::milliseconds>(
	std::chrono::system_clock::now().time_since_epoch()
).count();
return nlohmann::json{
	// 로그에서 now()는 부담 안됨.
	{"timestamp", ts},
	{"event", event},
	{"thread_id", thread_id},
	{"msg", msg},
	{"data", data}
}.dump();
```
__로그 필드 설명__  
timestamp - 시간   
event - 발생한 이벤트 종류 (클래스 구분)  
thread-id - 로그가 호출된 스레드  
msg - 로그 발생지점 구분 (메서드 구분)  
data: 부가 데이터. key-value 형식의 JSON 객체로 필요한 정보를 구조적으로 기록

### 로그 종류
- Core System
	- 프로세스 시작/종료
	- 스레드 생성/종료
	- 구성 요소 초기화
- Game play 
	- Zone 이동 요청
	- (※ 현재 단계에서는 게임 플레이 기록은 최소화하고 성능 중심으로 유지)
	- ~~(플레이 로그는 전체를 기록하면 안되고, 일단 메모리에 기록 후 특정 조건을 만족할 경우만 로그를 기록해야한다.)~~
- Error / Exception Logs
	- function_name
	- thread_id
	- exception
- Performance Logs
	- Zone 로직 TPS
	- 객체 풀 크기
	- lock-free 작업 큐의 enqueue, pop 횟수

### 로그 처리 원칙
책임 원칙
- 로그는 반드시 '주체가 명확한 레이어'에서만 남긴다.
- 하위 레이어는 가능한 한 로직 수행만 담당하고,
- 상위 레이어에서 상태를 조합해 로그를 기록한다.
- 예시
	- RingBuffer → 하위 레이어, 로그 없음
	- ClientContext → 상위 레이어, 세션 ID 등 주체가 명확하므로 로그 기록 가능

과도한 로깅 금지
- 초당 수백~수천 번 호출되는 핵심 루프에서 무분별한 로그는 성능을 해칠 수 있다.
- 성능 민감 구간은 “집계 후 1초 단위 perf log 출력” 형태로 제한한다.

## 4. 로그 처리 과정
모니터링을 위한 성능 지표는 일반 로그와 분리하여 다음과 같은 흐름으로 처리된다.

1. 애플리케이션 레벨 수집기
- 서버 내부에 성능 지표 수집기(collector)를 두고  
  전용 스레드가 주기적으로 TPS, 세션 수, 큐 길이 등을 구조화 로그 형태로 기록한다.
- 로그는 사전에 정의된 로컬 경로에 저장된다.  
2. Promtail 수집기
- 로컬 파일 시스템의 변경을 감지하고 새로추가된 로그를 읽는다.
- 해당 로그를 Loki로 전송한다.
3. Loki (로그 저장소)
- 전송된 구조화 로그를 시계열 기반으로 저장한다.
- Label 기반 검색 및 필터링 기능을 제공한다.
4. Grafana 시각화
- Loki에 대해 쿼리를 수행하여 원하는 지표를 가져온다.
- 대시보드에서 실시간 그래프를 구성한다.

## 5. 모니터링 지표
![이미지 로드 실패](../../../images/2000_grafana_latest.png)
> Grafana 대시보드

Jitter - Ping 처리 과정에서 RTT가 평균보다 크게 벗어난 횟수를 추적한다. TCP에서 사용되는 Jacobson/Karels 알고리즘을 기반으로 jitter를 판단하였다. (EWMA 기반)  
- 기존에는 RTT의 절대값을 기준으로 판단했으나, 클라이언트마다 네트워크 환경이 다르기 때문에 절대값 기준은 무의미하다고 판단하였다. (인터넷이 느린 환경의 유저는 항상 그 절대값을 벗어나게 된다)   
- 모니터링 중 jitter count가 갑자기 크게 증가하면, IOCP 워커 스레드의 지표가 문제 없는 경우 서버와 가까운 네트워크 장비에서 문제가 발생했을 가능성이 높다.  

Connection - 현재 연결 수를 나타낸다.   
contextPool, overlappedExPool, packetPool, bigPacketPool - 객체풀의 개수를 측정한다. 서버 병목 발생시 이 부분에서 고갈이 나타난다. 부하 발생시에도 버틸 수 있도록 테스트를 통해 적절한 수치를 설정해야한다.  
flushQueue - 종료된 context에서 내부 작업까지 완료되고 반납을 대기하는 큐.   
chat send - 채팅 패킷 발생 수 추적. 각각의 전송대상수를 반영하여 기록.   
broadcast send count - broadcast 스레드에서 패킷의 전송대상수를 반영하여 기록.   
zone TPS - 각 zone의 TPS 추적
iocp worker thread recv - 각 IOCP 워커 스레드의 recv 완료 작업 처리수를 기록, 분산 처리가 잘 이루어지는 지 확인 가능.  
broadcast queue - broadcast는 lock-free 작업큐를 사용하기 때문에 작업 발생량과 처리량을 추적하기위해, push, pop count를 추적한다.
broadcast work drop count - lock-free 작업큐에서 queue가 가득차 push에 실패하는 횟수를 추적한다. (broadcast queue에서 실제로 drop이 발생했는지 추적하기 위해 추가한 지표)

zone 내부 지표
- actionFieldCount: Cell에 기록된 `ActionResult` 필드 수 (`cell.actionResults.size()` 합계). 수신자 수나 실제 송신 성공 수가 아니다.
- deltaFieldCount: delta 업데이트 필드 수 
- character count: zone 내부 캐릭터 수 
- monster delta field count: 몬스터 delta 업데이트 필드 수 
- monster count: zone 내부 몬스터 수
- processed work: zone에서 처리한 입력(packet) 수
- hit count: skill 처리 중 hit 판정 발생 횟수
- work drop count: lock-free 작업 큐 push 실패 횟수 

## 6. TPS 측정 방식
게임 서버의 Zone Thread는 시간 기반 로직 처리가 핵심이며, 일정한 TPS를 유지하는 것이 매우 중요하다.  
시간 기반 처리 요소:
- 스킬 스케줄링
- 쿨타임 감소
- HP/MP 등 자원 회복 로직
- 버프/디버프 지속 시간 처리
- AI Tick 등

 
서버 TPS가 떨어지면:
- 스킬 반응이 느려지고,
- 쿨타임이 비정상적으로 작동하며,
- 몬스터 AI가 느려지거나 틱이 밀리는 현상이 발생한다.

따라서 TPS는 Zone Thread의 건강 상태를 나타내는 핵심 지표이며
다음과 같은 방식으로 측정한다.
- zone thread에서 collector에 매 틱 counter 메서드를 수행한다.
- collector에서 1초에 한번씩 수집된 counter를 로그로 남기고 0으로 초기화한다.
	- 현재까지 집계된 Tick Count(TPS 값)를 로그로 기록한다.
	- 기록 후 Counter 값을 0으로 초기화한다.
	- 이후 1초 동안 Sleep하여 다음 측정을 대기한다.
	
__정확도 및 오차__
- Collector가 로그 기록 후 1초 Sleep을 수행하기 때문에,
  실제 1초 기준과 완전히 일치하지 않아 소폭의 오차가 발생한다.
- 이에 따라 TPS 값은 보통 19 ~ 21 범위에서 측정된다.

## 7. 참고
- [NetPerfCollector](../../../NetLibrary/PerfCollector.ixx)  
- [CorePerfCollector](../../../CoreLib/PerfCollector.ixx)  
- [Logger.ixx](../../../ExternalLib/Logger.ixx)  
- [Logger.JsonFormatter.ixx](../../../ExternalLib/Logger.JsonFormatter.ixx)  

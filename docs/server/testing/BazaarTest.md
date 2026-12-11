# 통합 거래소 테스트 (BazaarTest)

## 1. 개요

**요약.** 거래소의 기능, 동시 구매 경합, 크래시 복구, 부하를 실제 DB에 연결해 검증한 기록이다.  
**검증 범위.** Test 6에서 구매 배송의 두 크래시 지점을 확인했다. 취소 반환 회귀(Test 9)는 별도 구현 항목이며 아래 과거 실행 결과에 포함하지 않는다. 등록 중 크래시 보상은 구현되지 않아 검증 범위에 없다.


## 2. 목적

- 기본 거래 흐름 (REGISTER → BUY → 배송 → CLAIM) 정상 동작 검증  
- Crash 시 배송의 exactly-once 수렴(유실·중복 없음) 확인  
- 동시 구매 경합 상황에서 정합성 검증
- lock contention 발생 수준 관측

## 3. 테스트 환경

- CacheLib를 인스턴스화하여 각 인스턴스를 GameServer 1개로 설정하여 테스트를 진행한다.   
- MockMessageQueue를 통해 CacheLib에 메시지를 직접 주입하고 응답을 수신하는 방식으로 동작한다. 
- 커넥션 풀 크기 - Game DB: 3, Bazaar DB: 3

## 4. 테스트

### 4.1 기본 기능 테스트 (Test 1 ~ 5)

| 테스트 | 설명 |
|--------|------|
| Test1 | 인벤토리 아이템 추가/제거 |
| Test2 | Currency (Gold) 추가/조회 |
| Test3 | Diamond 추가/조회 |
| Test4 | Bazaar 기본 동작 (REGISTER → BUY → CHECK_OUTBOX 배송 → CLAIM) + 중복 배송 방어(CheckOutbox 2회 → 수량 불변, outbox CLAIMED 수렴) |
| Test5 | Seller 오프라인 상태에서 BUY + Seller 재접속 CLAIM + Buyer 재접속 CHECK_OUTBOX 수령 |

__결과__   
![이미지 로드 실패](../../../images/TestBazaar.png)

- Test1: 아이템 추가/제거 정상 동작 확인 (인벤토리 상태 변화 확인)
- Test2: Gold 추가 및 조회 정상 동작 확인 (Gold 상태 변화 확인)
- Test3: Diamond 추가 및 조회 정상 동작 확인 (Diamond 상태 변화 확인)
- Test4: 기본 거래 흐름 정상 동작 확인 (bazaar 상태 변화, 구매자 diamond 차감, 판매자 다이아몬드 지급)
- Test5: 판매자가 오프라인 상태에서도 BUY가 정상 처리되고, 판매자 재접속 시 CLAIM이 정상 처리 확인. 

### 4.2 Crash 상황 테스트 (Test 6) — exactly-once 배송 검증  

Outbox·Inbox 배송 파이프라인의 두 취약 지점에서 크래시를 유발하고, 재시작 후 **유실도 중복도 없이** 수렴하는지 확인한다.  
크래시 지점은 매크로가 아니라 **환경변수**로 제어한다 (재빌드 불필요, `Cache::CrashPoint`).  

__실행 방법__ (Windows 명령 프롬프트 `cmd.exe`, 2단계):

빌드한 `MainServer.exe`와 종속 DLL이 있는 출력 디렉터리에서 실행한다. 실제 출력 위치는 빌드 설정에서 확인한다. 아래 명령은 [main.cpp](../../../MainServer/main.cpp)와 [IntegrationTestBazaar.ixx](../../../MainServer/IntegrationTestBazaar.ixx)의 모드 분기를 따른다. 기록된 실행 결과는 아래 스크린샷의 측정 당시 결과다.

테스트는 실제 Game·Bazaar DB에 연결하고 거래소 테스트 데이터를 정리·변경한다. 해당 테스트의 캐릭터·재화 데이터와 `sp_bazaar_buy`·`sp_bazaar_cancel`·`sp_bazaar_claim`이 준비된 테스트 DB를 사용한다. 두 단계는 같은 작업 디렉터리와 DB를 유지한다. 상대경로 `wal/bazaar-test/<node>/redo.*`도 보존한다.

1단계는 `DELIVER`로 배송 반영 후 flush 전 크래시를 유발한다. 다른 지점을 확인할 때는 값을 `CLAIM`으로 바꾸어 각 1·2단계를 수행한다.

```bat
set TEST_CACHE=
set TEST_CACHE_DURABLE=
set TEST_MODE=
set TEST_BAZAAR=1
set CRASH_VERIFY=
set CRASH_POINT=DELIVER
.\MainServer.exe
```

1단계의 abort 후에는 DB나 WAL을 정리하지 않고 2단계를 실행한다.

```bat
set CRASH_POINT=
set CRASH_VERIFY=1
.\MainServer.exe
```

복구 결과를 확인한 뒤 일반 서버 기동으로 돌아갈 때는 `set TEST_BAZAAR=`와 `set CRASH_VERIFY=`로 이 셸의 테스트 모드를 해제한다.

__크래시 지점과 기대 결과__:  

| 지점 | 타이밍 | 크래시 직후 DB | 복구(2단계) 기대 |
|------|--------|---------------|-----------------|
| `DELIVER` | 배송(DeliverItem) 반영 후, blob flush 전 | 인벤토리에 아이템 없음 + outbox READY | 재배송 (delivered=1) → 아이템 정확히 1개 |
| `CLAIM` | blob flush 성공 후, outbox CLAIM 전 | 인벤토리에 아이템 있음 + outbox READY | dedup 스킵 (duplicated=1) → 수량 불변, flush 후 CLAIMED |

두 경우 모두 최종 상태는 동일해야 한다: **수량 = 재시도 전 + delivered, outbox 전부 CLAIMED**.  
DELIVER 케이스는 재배송으로 유실이 없는지를, CLAIM 케이스는 dedup으로 중복이 생기지 않는지를 확인한다.  

__결과__:  

![이미지 로드 실패](../../../images/TestBazaar6-1.png)
> DELIVER 크래시: 배송 반영 후 flush 전 abort — outbox READY, 인벤토리 미반영 상태

![이미지 로드 실패](../../../images/TestBazaar6-2.png)
> 복구: 재배송(delivered=1)으로 수량 6 → 7 (재시도 전 + delivered), outbox CLAIMED — **유실 없음**

![이미지 로드 실패](../../../images/TestBazaar6-3.png)
> CLAIM 크래시: 인벤토리 flush 후 outbox CLAIM 전 abort — 배송 자체는 이미 durable, outbox만 READY로 남음

![이미지 로드 실패](../../../images/TestBazaar6-4.png)
> 복구: CLAIM 크래시는 인벤토리가 이미 DB에 반영된 상태이므로, dedup이 재배송을 스킵(duplicated=1)하고
> **아이템 수량 변화 없이 outbox만 READY → CLAIMED로 전환** — **중복 없음**.

### 4.3 경합 상황 테스트 (Test 7)

__시나리오__: buyer 10명이 listing 5개에 동시에 구매를 요청한다.

__목적__: 동시 구매 경합 상황에서 CAS로 중복 구매가 발생하지 않음을 검증

| 항목 | 값 |
|------|-----|
| Buyer 수 | 10 |
| Listing 수 | 5 |
| 총 요청 수 | 50 |
| 기대 성공 | 5 |
| 기대 실패 | 45 |

__결과__

![이미지 로드 실패](../../../images/TestBazaar7.png)

| 항목 | 결과 |
|------|------|
| 성공 | 5 |
| 실패 | 45 |
| commit | +5 |
| rollback | +45 |
| lock_waits | +1 |

### 4.4 부하 테스트 - lock contention 관측 (Test 8)

__목적__: 서버 성능 검증보다는 단일 listing에 대한 최대 lock contention이 얼마나 발생하는지 관측하는 것이 목적

__시나리오__: buyer 40명이 listing 하나에 동시에 구매를 요청한다.

| 항목 | 값 |
|------|-----|
| Buyer 수 | 40 (Server 20 × 2) |
| Listing 수 | 1 |
| 총 요청 수 | 40 |
| 기대 성공 | 1 |
| 기대 실패 | 39 |

__결과__ 

![이미지 로드 실패](../../../images/TestBazaar8-1.png)

| 항목 | 결과 |
|------|------|
| 성공 | 1 |
| 실패 | 39 |
| commit | +1 |
| rollback | +39 |
| lock_waits | +14 |
| lock_time | +1 ms |
| lock_time_avg | 1 ms |

__slow query 관측 결과__
![이미지 로드 실패](../../../images/TestBazaar8-2.png)

전부 2ms 내외로 측정되었으며, stored procedure의 max_rows_examined도 4~5로 측정되어 풀스캔 없이 필요한 row만 접근하는 것을 확인할 수 있다.  
stored procedure 40회 호출 중 3회만 slow query로 기록되었으며, 이는 lock contention으로 인해 query_time이 1ms 임계값을 초과한 것으로 추정된다.   
나머지 37회는 1ms 미만에 처리되어 기록되지 않았다.   
임계값을 1ms로 설정했기 때문에 관측된 수치인 것일 뿐 실제로는 전부 정상범위 내에서 처리된 것이다. 

### 4.5 취소 반환 회귀 (Test 9) — 구현 범위

`TEST_BAZAAR=1`, `TEST_MODE=CANCEL`로 `Test9_CancelOutbox`를 별도 실행할 수 있다. 기본 전체 모드에도 포함된다. 크래시 모드가 먼저 선택되므로 `CRASH_POINT`와 `CRASH_VERIFY`는 비워야 한다.

이 테스트는 40,000개짜리 테스트 listing을 취소하고, 캐시 배송과 독립적으로 반환 Outbox가 남는지, 반복 취소가 동일 event_id와 단일 행을 유지하는지, CLAIMED 이후 재취소가 `delivery_pending=0`을 반환하는지를 Release에서도 활성인 검사로 확인하도록 구현했다. 기존 DB에는 `sp_bazaar_cancel`이 필요하다. 앞의 기존 스크린샷은 당시 실행 결과이며, 이 회귀 항목의 실행 결과를 대신하지 않는다. 이 문서에는 Test 9의 실행 결과가 남아 있지 않다.

## 5. 테스트 결과 정리

| 테스트 | 결과 | 비고 |
|--------|------|------|
| 기본 기능 (1~5) | 통과 | Test4에 배송·중복 방어(dedup), Test5에 buyer 재접속 수령 포함 |
| Crash 시나리오 (6) | 통과 | DELIVER: 재배송으로 유실 없음 / CLAIM: dedup 스킵으로 중복 없음 — exactly-once 수렴 |
| 경합 상황 (7) | 통과 | 정합성 검증 — 중복 구매 없음 |
| lock contention (8) | 통과 | 단일 listing 40 동시 요청 — lock_waits: 14회, lock_time_avg: 1ms |

__lock_waits는 발생했지만 lock_time은 짧았던 이유__
40건의 동시 요청 중 14건이 실제로 락 대기를 겪었으므로 경합 자체는 발생했다. 다만 대기 시간은 평균 1ms로 매우 짧았는데, 그 이유는 다음과 같다.  
- 테스트 환경에서 요청 타이밍을 정확히 일치시킬 수 없어, 14건 각각의 대기가 다수 요청이 동시에 몰린 것이 아니라 소수 요청끼리 겹친 수준에 그쳤다.
- stored procedure로 트랜잭션이 DB 내부에서 완결되어 lock holding time 자체가 짧다.

## 6. 참고

동시에 생성되는 테스트 캐시 노드에는 seller/buyer/부하 작업별로 서로 다른 `wal/bazaar-test/<node>/redo` prefix를 부여한다. 크래시 1·2단계는 같은 buyer prefix를 재사용한다. 테스트용 WAL과 DB의 lastLsn은 함께 보존해야 한다.

- [IntegrationTestBazaar.ixx](../../../MainServer/IntegrationTestBazaar.ixx)

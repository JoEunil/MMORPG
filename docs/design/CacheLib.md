# CacheLib

## 1. 개요
**요약.** 인벤토리·골드를 메모리에서 변경하고 모아서 DB에 쓰는 In-Process Write-Back 캐시의 구조와 DB 연동 흐름이다.  
**현재 상태.** 인벤토리와 골드에 적용했고, 인벤토리는 WAL로 DB 반영 전 장애에 대비한다. 세부 동작은 인벤토리를 기준으로 설명한다.  
**회고.** 세션과 무관한 캐시에 LRU와 Write-Back을 함께 적용한 것은 잘못된 선택이었다. 퇴출이 실패할 수 있는 DB 쓰기가 되어 상태 처리가 복잡해졌다. 원인과 적합한 구조는 [CacheLib 정합성 설계](CacheLib_Consistency.md)의 회고 절에 정리했다.


## 2. 캐시 배치 전략

캐시 서버를 별도 클러스터로 분리할지, 게임 서버에 직접 탑재할지는 데이터 특성에 따라 결정하였다.

__In-Process 캐시 (게임 서버 내 탑재)__

인벤토리와 같이 레이턴시에 민감한 데이터는 게임 서버에 직접 탑재한다.
- 별도 캐시 서버와의 네트워크 통신 비용 제거
- 현대 서버의 메모리 용량과 성능상 분리의 이점이 크지 않음

__External 캐시 (별도 캐시 서버)__

여러 서버가 공유해야 하고 지연 시간에 민감하지 않은 데이터는 Redis 같은 별도 캐시 서버에서 처리하는 것이 적합하다.

__Redis__

Redis는 캐시 안정성이 입증되었고 클러스터(샤드) 지원 등 
운영 측면에서 장점이 있다.

다만 Redis를 캐시로 사용하는 경우 게임 서버가 캐시 조회/업데이트와 
DB 조회/업데이트를 모두 직접 처리해야 하며, Redis에 맞는 형태로 
데이터를 파싱해야 한다.

```
[ 클라이언트 ] ──→ [ 게임 서버 ] ──→ [ Redis ]
                       ↑  ↓
                       [ DB ]
```

본 프로젝트에서는 Write-Back을 캐시 서버 내부에서 직접 처리하는 것을 목적으로 In-Process 캐시를 직접 구현하였다.


## 3. 목적

부하가 큰 DB IO를 줄여 게임 서버의 안정성을 높이기 위해 In-Process 메모리 캐시를 사용하여 DB write-back 구조를 설계하였다.  
Inventory 데이터를 기준으로 구체적인 캐시 동작을 설계하고 검증한다.

```
[ 클라이언트 ] ──→ [ 게임 서버 ] ──→ [ CacheLib (In-Memory) ]
                                              ↓ write-back
                                          [ DB ]
```


## 4. 구조
### 서버 동작 흐름

| 색상 | 구분 |
|---|---|
| 흰색 | 요청 처리·공유 저장소 |
| 노란색 | FlushDispatcher |
| 파란색 | DBWorker·CacheFlush |

__Write-Back__

![이미지 로드 실패](../../images/Write-Back.png)


update 요청이 CacheStorage에 반영된 후 일정 시간이 지나면 FlushDispatcher가 dirty 데이터를 감지하여 CacheFlush를 통해 DB에 write-back한다.

__Read-Through__

![이미지 로드 실패](../../images/Read-Through.png)


캐시 미스 발생 시 비동기 DB 적재를 요청하고, 현재 조회에는 `DB_READING`을 반환한다. DB 적재 완료 후 재조회하면 데이터를 얻을 수 있다.


### 공용 템플릿 메서드

| 메서드 | 설명 |
|---|---|
| `TryGet` | 캐시에서 데이터 조회 시도 |
| `Rollback` | DB 쓰기 실패 시 재시도(재flush) 처리. 처음 2회는 즉시 재시도, 3회째부터는 `dirty_list` 재등록으로 백오프하여 운영 중에는 계속 재시도(데이터는 버리지 않음) |
| `WriteDone` | 발행 generation이 일치하는 완료만 적용하고 in-flight 해제. eviction 대상이면서 추가 dirty가 없는 항목만 제거한다 |
| `ForEachDirty` | dirty 상태의 캐시 항목 순회 |
| `BeginLoad` | DB 조회를 선점한다. 결과는 선점함·이미 읽는 중·이미 있음 중 하나이며, 중복 조회를 막는다 |
| `InsertLocked` | 조회 결과를 캐시에 넣고 크기를 정리한다 |
| `EvictOverflowLocked` | LRU 뒤에서부터 한도 아래로 정리한다. 기록 중인 항목은 건너뛰고, 방금 넣은 항목은 지우지 않는다 |
| `ApplyLoadResultLocked` | DB 조회 결과를 적재하고, 결과가 없으면 조회 중 예약을 해제 |

> `dirty_list`는 snapshot 발행에 성공했을 때 제거한다. 같은 키의 flush는 하나만 in-flight로 허용하며, DB I/O 중 새 변경은 다시 dirty로 남긴다. snapshot의 generation을 완료·롤백 콜백과 비교해 과거 콜백이 새 작업을 지우지 못하게 한다. in-flight entry는 LRU에서도 즉시 제거하지 않는다. CLAIM 재시도가 필요하면 `WriteDone`이 dirty를 유지한다.

### 개별 캐시 메서드

| 메서드 | 설명 |
|---|---|
| `LoadFromDB` | DB에서 데이터를 읽어 캐시에 적재 |
| `Getter` | 캐시 데이터 반환 |
| `PartialUpdate` | 캐시 데이터 부분 업데이트 |
| `GetFlushCommand` | DB write-back용 FlushCommand 생성 |
| `ResultToString` | 캐시 데이터를 문자열로 변환 (로깅용) |

### 사용자 접근 패턴 (Inventory 기준)

__Read__
```
Getter → GetOrLoad → TryGet
    → cache hit  → 데이터 복사 반환
    → cache miss → LoadFromDB → 비동기 DB 작업 등록 → DB_READING 반환
        → DB 작업 완료 → 캐시 적재 → 이후 재조회 시 데이터 반환
```

- 조회 호출은 DB 적재 완료를 기다리지 않는다. `DB_READING`은 조회 실패가 아니라 적재 중 상태이며, DB 작업 등록이 거절되면 `EMPTY`를 반환한다.
- `LoadEquipmentState`는 완료 콜백을 등록해 캐시 적재 후 결과를 받는 별도 경로다.

__Zone 워커의 직접 접근__

- Zone 워커는 `IInventoryOperations`를 통해 장비 상태 조회·장비 변경·아이템 소비를 동기 호출한다. 이 경로는 Cache 요청 메시지 큐를 거치지 않는다.
- 캐시 내부의 샤드 mutex로 공유 상태를 보호하고, 조회 결과나 변경 결과를 반환한 뒤 Zone의 게임 상태 처리를 이어간다. 동기 호출이지만 DB 조회 완료까지 기다리는 방식은 아니며, 캐시가 준비되지 않으면 `Busy` 등의 상태를 반환한다.
- 인벤토리 변경은 WAL append 후 캐시에 반영하고 dirty로 표시한다. DB write-back은 별도 워커에서 처리한다.

__Update__
```
클라이언트 요청
    → TryGet
        → PartialUpdate → dirty 마킹 → 응답
            → FlushDispatcher → GetFlushCommand → DB write-back
                → 성공 → WriteDone
                → 실패 → Rollback
```

__종료 처리__

정상 종료는 입력 큐와 DB 작업 워커를 drain한 뒤 마지막 rollback까지 반영한 dirty snapshot을 여러 batch로 저장한다. 배송 CLAIM 이후 변경된 Inbox head도 추가 flush하고 WAL을 최종 fsync한다. 큐 drain이 DB 저장 성공을 뜻하지는 않는다.

종료 순서와 캐릭터 상태 저장의 실패 범위는 [Graceful Shutdown](GracefulShutdown.md), 캐시 flush 실패와 종료 시 재시도 한계는 [캐시 정합성 설계](CacheLib_Consistency.md)를 따른다. 인벤토리는 남은 WAL에 복구를 의존할 수 있지만 Gold에는 WAL이 없다. append·fsync의 장애별 보장 범위는 [WAL](WAL.md)에 정리했다.

### CacheLib 아키텍처

![이미지 로드 실패](../../images/CacheLibArchitecture.png)
>CacheLib 아키텍처

## 5. 특징

- __샤드 기반 lock 분리__ — CacheStorage 내부적으로 샤드 단위로 mutex를 분리하여 lock 경합을 최소화
- **의존성 연결.** Cache의 내부 컴포넌트는 생성자에서 필요한 참조를 받는다. `CacheFlush`는 인벤토리 flush 완료 콜백으로 WAL에 LSN을 알린다. Core로 돌아가는 응답은 Core 생성 후 연결한 중계 객체를 거친다. 인벤토리 검증과 WAL 재생에는 서버가 제공한 읽기 전용 아이템 테이블을 사용한다.
- __TOCTOU 처리__ — 캐시 조회 후 lock 획득 시 상태를 다시 확인하는 구조로 Time-of-check to time-of-use 경쟁 상황을 방지하였다
- __LRU eviction__ — eviction 발생 시 데이터를 즉시 제거하지 않고 LRU 리스트에서만 제거 후 DB write-back 완료 후 최종 제거. 크기 한도는 느슨하게 지켜서, 기록 중인 항목은 건너뛰고 넘친 크기는 다음 삽입에서 되찾는다.
- __WAL 기반 장애 복구__ — 인벤토리 변경과 WAL append를 하나의 shard 임계구역에서 처리하며, 장애 후 파일에 남은 유효 레코드로 Dirty 데이터를 복원한다. 비동기 fsync 이전 tail과 Gold는 보장 범위에서 구분한다. 상세 설계는 WAL 설계 문서 참고

## 6. 참고
- [CacheLib 정합성 설계 문서](CacheLib_Consistency.md)
- [CacheLib 단위 테스트 문서](../testing/CacheLib_Test.md)


# CacheLib 정합성 설계

## 1. 개요
**요약.** 캐시 항목 상태(읽는 중·사용 가능·내보내는 중)와 flush 세대로 캐시와 DB의 정합성을 유지하는 방식과, WAL로 복구할 수 있는 장애 범위를 정리한다.  
**현재 상태.** 상태 전이와 WAL 복구는 인벤토리 캐시에 적용했고, 골드는 WAL 없이 Write-Back만 사용한다.  
**회고.** 세션과 무관한 캐시에 LRU와 Write-Back을 함께 적용한 것은 잘못된 선택이었다. 이 문서의 상태 장치 대부분이 이 결합에서 생겼다. 

## 2. 목적

캐시 데이터의 상태값으로 캐시와 DB 사이의 정합성을 유지하고, WAL로 DB에 반영되기 전의 변경을 장애 후 복구하도록 설계하였다.

## 3. 구현

### 캐시 항목 상태

항목에 저장하는 상태(`EntryState`)와 작업 결과(`CACHE_STATUS`)를 나눴다. 항목에는 아래 세 상태만 들어가고, `EMPTY`·`BLOCKED`·`DUPLICATED`는 함수가 돌려주는 결과로만 쓴다. 조회 결과는 항목 전체가 아니라 상태와 데이터만 담은 `CacheRead`로 돌려준다.

```cpp
enum class EntryState : uint8_t {
    Reading,    // DB 조회 중. 같은 키의 중복 조회를 막는다
    Available,  // 정상 접근 가능
    Evicting,   // LRU에서 빠졌고, 기록이 끝나면 지운다
};

struct FlushState {
    bool inFlight;        // 기록 중인 스냅샷이 있다
    uint64_t generation;  // 기록 중인 스냅샷의 세대 번호
    uint8_t rollbackCnt;  // 연속 실패 횟수
};

template<typename T>
struct CacheItem {
    uint64_t lastModified;
    EntryState state;
    FlushState flush;
    T data;
};
```

### 상태 전이

샤드는 항목 맵 외에 LRU 목록과 dirty 목록을 함께 관리한다. 항목 상태와 두 목록, `flush.inFlight`를 합치면 실제 상태는 다음과 같다.

| 상태 | `state` | LRU | dirty | `flush.inFlight` |
|---|---|---|---|---|
| 없음 | 항목 없음 | - | - | - |
| 읽는 중 | Reading | X | X | X |
| 깨끗 | Available | O | X | X |
| 변경됨 | Available | O | O | X |
| 기록 중 | Available | O | 기록 시작 후 다시 바뀌었으면 O | O |
| 내보내는 중 | Evicting | X | X | O |

| 사건 | 함수 | 전 상태 → 후 상태 | 부수 효과 |
|---|---|---|---|
| 로드 선점 | `BeginLoad`, `BeginLoadLocked` | 없음 → 읽는 중 | 이미 있으면 바꾸지 않고 `Reading`·`Present`를 돌려준다 |
| 로드 성공 | `ApplyLoadResultLocked` | 읽는 중 → 깨끗 | LRU 앞에 넣고 크기를 정리한다 |
| 로드 실패 | `ApplyLoadResultLocked` | 읽는 중 → 없음 | |
| WAL 재생 | `RestoreEntry` | 없음 → 변경됨 | LRU 앞에 넣고 크기를 정리한다 |
| 변경 | `MarkDirtyLocked` | 깨끗·변경됨·기록 중 → 변경됨·기록 중 | Available일 때만 바꿀 수 있다 |
| 주기 flush | `ForEachDirty` | 변경됨 → 기록 중 | 세대를 올리고 dirty에서 뺀다. 맡기지 못하면 변경됨으로 남는다 |
| 크기 정리 | `EvictOverflowLocked` | 깨끗 → 없음, 변경됨 → 내보내는 중 | 기록 중인 항목은 건너뛴다 |
| 기록 성공 | `WriteDone` | 기록 중 → 깨끗·변경됨, 내보내는 중 → 없음 | 세대가 다르면 무시한다. 연속 실패 횟수를 초기화한다 |
| CLAIM 재시도 | `WriteDone(retryClaim)` | 기록 중·내보내는 중 → 변경됨 | 연속 실패 횟수를 올리고, 내보내는 중이면 LRU로 되돌린다 |
| 기록 실패 | `Rollback` | 기록 중·내보내는 중 → 기록 중 | 세대가 다르면 무시한다. LRU로 되돌린 뒤 바로 다시 맡긴다 |
| | | → 변경됨 | 다시 맡기지 못했거나 `FLUSH_ROLLBACK_LIMIT`(3)번 이어지면 주기 flush를 기다린다 |
| 보상 지급 | `RestoreEvictingEntryLocked` | 내보내는 중 → 기록 중 | LRU로 되돌린 뒤 변경한다. 기록 중인 세대는 그대로 둔다 |

### 크기 한도

샤드별 LRU 크기 한도(`MAX_CACHE_SIZE`)는 느슨하게 지킨다. 삽입할 때마다 LRU 뒤에서부터 한도 아래로 내려갈 때까지 정리하되, 한 번에 최대 `EVICT_SCAN_LIMIT`(8)개만 살핀다.

- 기록 중인 항목은 완료 콜백이 올 때까지 지우지 않고 건너뛰며, 그 앞의 항목을 정리한다.
- 변경된 항목의 기록을 맡기지 못하면 그 항목을 남긴 채 이번 정리를 멈추고, 다음 삽입에서 다시 시도한다.
- 방금 넣은 항목은 지우지 않는다. 그래서 로드한 데이터와 WAL 재생 데이터가 크기 정리 때문에 사라지지 않는다.

이전에는 삽입 한 번에 LRU 맨 뒤 하나만 살폈다. 맨 뒤 항목이 기록 중이면 정리를 건너뛰어 넘친 크기가 줄지 않았고, 기록을 맡기지 못하면 방금 넣은 항목을 지웠다.

### EVICTING 상태 도입

__도입 배경__

LRU overflow 발생 시 evict 대상 데이터를 즉시 삭제하지 않고 EVICTING 상태로 전환한다.  
DB write 완료 이후 실제 삭제 처리하며, 실패 시 Rollback 처리한다.

__목적__

LRU overflow로 evict되는 데이터가 DB에 최신 상태로 write되지 않은 상태에서 read가 발생하면 캐시와 DB의 정합성이 깨질 수 있다.  
EVICTING 상태를 도입하여, **이번 flush 시도가 진행되는 동안만** 해당 데이터에 대한 접근을 차단한다 — "곧 삭제될 데이터를 읽는 것"을 막는 게 목적이므로, 삭제가 임박하지 않은 순간(=flush 실패가 확인된 순간)까지 막을 필요는 없다.

### 처리 흐름

```
LRU overflow 발생
    → evict 대상 선정
    → EVICTING 상태로 전환 (접근 차단)
    → DB write-back 시도
        → 성공 (WriteDone) → 데이터 삭제
        → 실패 (Rollback)  → 즉시 AVAILABLE로 복귀 + LRU 리스트 재등록 (eviction 시도 취소)
            → 이후 일반 dirty entry와 동일하게 재시도 (처음 2회는 즉시, 3회째부터는 dirty 재마킹으로 30초 주기 백오프)
```

**접근 차단은 실패하는 순간 즉시 풀린다.** flush가 실패하면 그 즉시 AVAILABLE로 되돌리고, 크기 정리에서 뺐던 LRU 리스트 등록도 복원한다(다시 넣지 않으면 이 entry가 LRU 추적에서 이탈해 `MAX_CACHE_SIZE` 상한을 우회하는 좀비 entry가 된다). 
eviction 시도는 취소되지만 dirty 데이터는 write가 성공할 때까지 버리지 않는다.

### DB_READING

__도입 배경__

캐시에 데이터가 적재되지 않은 상태에서 여러 read 요청이 한꺼번에 들어오면, 같은 DB read가 불필요하게 여러 번 실행된다.

__목적__

DB read 작업의 중복 처리를 줄이기 위함. 

### 처리 흐름

```
캐시 조회 요청
→ 캐시 miss
→ 해당 키에 DB_READING 상태 마킹
→ DB 조회 요청 (비동기)
→ 이후 동일 키 요청 들어오면
    → DB_READING 상태 감지
    → 중복 DB 조회 차단
    → 호출자가 재시도 처리. (클라이언트 로직으로)
→ DB 조회 완료
→ 캐시에 기록
→ AVAILABLE 상태 마킹
```

### WAL(Write-Ahead Log)

__도입 전__: durability는 전적으로 주기적 DB flush(`FlushDispatcher`, 마지막 변경 후 30초)에 의존했다. 이 30초 창 안에 서버가 죽으면 그 구간의 변경은 그대로 유실됐다.

__도입 후__: 인벤토리 변경을 같은 shard 임계구역 안에서 WAL에 append하여, DB write-back 이전 장애의 복구 범위를 넓혔다. 현재 보호 대상은 인벤토리뿐이며 Gold는 WAL에 기록하지 않는다. 매 append는 `fwrite`와 동기 `fflush` 성공 후 정상 LSN을 반환한다. 디스크 `fsync`만 기본 목표 20ms 주기로 비동기 수행하며, 응답 전에 fsync 완료를 기다리지 않으므로 OS 캐시의 미동기 tail과 I/O 장애 구간의 유실 가능성은 남는다.

서버 장애가 발생하면 WAL Replay로 Flush되지 않은 데이터를 캐시에 복원한 뒤, 백그라운드 Write-Back으로 DB와 다시 동기화한다.  

WAL의 LSN 관리, Segment Rotation, CRC 검증, Replay 및 Truncate 정책 등 자세한 구현은 [WAL.md](WAL.md)에서 설명한다.  


## 4. 정합성 보장 범위

캐시와 DB 사이는 write-back 주기만큼 벌어지는 최종 일관성이다. 캐시가 먼저 바뀌고, DB는 flush가 성공한 뒤에 같은 값이 된다. 아래 내용은 단일 캐시 연산을 기준으로 하며, 여러 연산에 걸친 정합성을 보장한다는 뜻은 아니다.

__캐시 내부 상태__
- 캐시 변경은 하나의 임계 구역에서 수행되므로, 변경 중인 중간 상태가 다른 스레드에 노출되지 않는다.
- EVICTING 상태인 키는 Getter/Update 접근을 차단하고, DB_READING 상태인 키는 중복 조회를 차단한다.
- 여러 연산에 걸친 정합성은 보장하지 않는다. 이를 보장하려면 캐시 레이어에서 DB 트랜잭션과 유사한 처리가 필요하다.

__캐시와 DB 사이의 반영__
- 같은 키의 flush는 하나만 in-flight로 허용하며, 완료·롤백 콜백은 발행 generation이 일치할 때만 적용한다. DB I/O 중의 새 변경은 dirty로 남겨 다음 snapshot에 포함한다.
- DB write 성공 시 `WriteDone`이 재시도 카운터를 초기화한다. eviction 대상이었던 키만 캐시에서 최종 제거되고, 그 외에는 AVAILABLE 상태로 캐시에 남아 계속 접근 가능하다 (write-back 캐시 본연의 동작 — flush됐다고 캐시에서 쫓아내지 않는다).
- DB write 실패 시 `Rollback`이 처리한다. eviction 취소·LRU 복원·재시도 순서는 3절 "EVICTING 상태 도입"의 처리 흐름을 따른다.
- 다만 이 재시도에는 상한이 없다. DB 장애가 길어지면 dirty entry가 계속 쌓이는데, evict하려면 DB write가 먼저 성공해야 하므로 그동안은 깨끗한 항목만 정리되고 `MAX_CACHE_SIZE` 상한은 실질적으로 강제되지 않는다. WAL이 기록 실패에 degraded mode를 두는 것처럼 flush 경로에도 같은 장치가 필요하다.

## 5. 장애 복구 범위

- 인벤토리 변경은 같은 shard 임계구역 안에서 WAL에 append한다. 재기동 시 파일에 남아 CRC 검증을 통과한 레코드까지 복구하며, 정상 LSN을 반환한 레코드는 CRT 버퍼에서 OS 캐시로 내려간 상태지만, fsync 전 OS 캐시의 tail은 시스템 장애 시 유실될 수 있다. append 실패 시 CRT 버퍼에 남거나 불완전하게 기록된 tail은 정상 기록으로 인정하지 않는다.
- Gold는 WAL 보호 대상이 아니며, 마지막 변경 후 30초 write-back 또는 정상 종료 시 DB 반영에 의존한다. 계속 변경되는 키에 대해 30초는 최대 유실 시간의 상한이 아니다.
- 서버 크래시 시 재기동 과정에서 WAL Replay로 flush되지 않은 Dirty 데이터를 캐시에 복원한다. 복원 판정은 `레코드 LSN > blob의 lastLsn` 비교이며, 몇 번을 재실행해도 같은 결과가 나오는 멱등한 절차다.
- 복원된 데이터는 이후 백그라운드 Write-Back을 통해 다시 DB와 동기화된다.
- 정상 종료는 입력 큐와 DB 작업 워커를 먼저 drain하여 마지막 rollback까지 반영한 뒤, dirty 데이터를 여러 batch로 DB에 저장하고 WAL을 최종 fsync한다. DB 저장이 성공한 경우 다음 부팅에서 해당 WAL 이미지는 `lastLsn` 비교로 skip한다. 종료 시 DB 저장이 3회 이상 실패한 항목은 첫 batch 이후 다시 발행하지 않고 dirty를 남긴 채 종료한다. 인벤토리는 남은 WAL 복구에 의존하고, WAL이 없는 Gold는 복구를 보장하지 않는다. 전체 종료 순서는 [Graceful Shutdown](GracefulShutdown.md)을 따른다.
- WAL 기록 또는 비동기 fsync 실패 중에도 메모리 변경과 DB write-back은 유지하지만, WAL에 남지 않은 변경은 복구하지 못할 수 있다. 재시도와 재개 후 전체 이미지 기록은 [WAL Degraded Mode](WAL.md)를 따른다. 마지막 변경 후 30초 조건은 최대 유실 시간의 상한이 아니다.

## 6. 회고: 범용 캐시 선택

인벤토리와 골드를 세션과 무관한 범용 캐시에 두고, LRU와 Write-Back을 함께 적용한 것은 잘못된 판단이었다.

__당시 판단 과정__

1. 인벤토리는 Zone의 실시간 이동·액션과 접근 성격이 다르다.
2. Redis 같은 외부 캐시는 네트워크 hop이 추가된다.
3. 프로세스 메모리에 두고 주기적으로 flush하면 DB I/O를 줄일 수 있다.
4. DB 워커와 가까우므로 거래소 처리도 쉬울 것이다.

1~3은 타당했다. 문제는 1에서 "Zone과 분리한다"를 "별도 저장 계층에 둔다"로 생각한 것이다. 데이터는 틱마다 읽고 쓰는 시뮬레이션 상태(위치, HP·MP, 스킬 쿨다운, 버프)와 가끔 바뀌고 틱과 무관한 상태(프로필, 인벤토리, 재화)로 나뉜다. 앞의 것은 Zone이, 뒤의 것은 세션 단위 소유자가 가지면 충분했다. 이 구분 없이 Zone 밖의 데이터를 키 기반 범용 캐시에 두면서 3절의 상태들이 생겼다. 4는 캐시 배치와 관계가 없었다. 거래소 배송의 Outbox/Inbox는 어느 구조에서도 필요하다.

__복잡성이 생긴 원인__

LRU만 쓰는 캐시는 단순하다. 캐시 데이터가 DB와 같으면 퇴출은 삭제로 끝난다. Write-Back과 결합하면 퇴출이 실패할 수 있는 DB 쓰기가 되고, LRU 때문에 접속 중인 캐릭터도 캐시에서 빠질 수 있다. 게임 규칙(장착 아이템 차감 금지, 보상 지급, 배송 중복 방지)이 캐시 안에 있으므로, 규칙마다 캐시 항목의 상태에 따라 분기해야 했다.

| 장치 | 원인 |
|---|---|
| `Evicting`, `RestoreEvicting`, `WriteDone`의 삭제 조건, 기록 중 항목 건너뛰기 | LRU × Write-Back: 퇴출이 쓰기 작업이 된다 |
| 세대 번호, `Rollback`, `rollbackCnt` | Write-Back의 비동기 flush. LRU가 없어도 필요하지만 더 단순해진다 |
| `Reading`, `pendingRewards`, `pendingEquipmentLoads` | LRU × 비동기 로드 × 게임 규칙의 변경 요청: 접속 중에도 캐시 miss가 난다 |
| dedup ring, `AdvanceInboxHead` | Outbox/Inbox 배송. 캐시 구조와 무관하게 필요하다 |

__적합한 구조__

캐릭터 데이터를 세션 수명 동안 Core 메모리에 두고, 한 곳에서만 순서대로 수정하는 구조가 더 적합하다. 이동·스킬에 쓰는 단일 소유와 이벤트 큐 모델을 인벤토리에도 적용하되, 소유자는 Zone이 아니라 세션 단위로 둔다.

- 로그인할 때 로드하고, 접속 중에는 메모리에 고정하며, 로그아웃할 때 저장한 뒤 내린다. 
- 다른 스레드의 변경 요청은 세션 단위 소유자의 작업 큐로 보낸다. 전투에 쓰는 장비 스탯처럼 틱에 필요한 값만 Zone에 이벤트로 알린다. 한 곳에서만 수정하므로 샤드 락과 `Reading`·`Evicting` 상태가 필요 없다.
- 저장할 때는 변경 버전과 함께 스냅샷을 복사해 DB 워커에 넘기고, 완료된 버전이 현재 버전과 같을 때만 dirty를 해제한다.
- 접속하지 않은 캐릭터에게 주는 아이템은 DB에 보관하고 접속 후 수령하게 한다. 거래소 Outbox → `CHECK_OUTBOX` 흐름이 이미 이 구조다.

## 7. 참고
- [WAL 설계 문서](WAL.md)
- [Cache Durability Test](../testing/CacheDurabilityTest.md)

# Cache Durability Test (WAL)

## 1. 개요
**요약.** DB flush 전에 서버를 강제 종료하고, 재기동 시 WAL로 인벤토리가 복구되는지와 복구를 반복해도 안전한지(멱등성)를 검증한 기록이다.  
**현재 상태.** WAL은 매 기록마다 fflush하고 fsync는 20ms 주기로 비동기 수행하며, 성공 응답 전에 fsync를 기다리지 않는다. 이 테스트의 복구 성공이 모든 크래시 타이밍의 무유실을 보장하지는 않는다.  

## 2. 목적
- flush(30초 주기) 이전 크래시 시, WAL Replay로 dirty 변경이 복구되는지 확인
- 복구를 반복 실행해도 중복 적용 없이 수량이 유지되는지(멱등성) 확인
- 크래시로 반쯤 쓰인 로그 꼬리(torn tail), CRC 손상, 세그먼트 회전 등 WAL 자체의 견고성을 통합 테스트로 별도 검증  

## 3. 테스트 환경
- CacheLib를 인스턴스화하여 GameServer 1개로 설정하고 테스트를 진행한다 (`MockMessageQueue`로 메시지 직접 주입).
- 크래시 지점은 매크로가 아니라 **환경변수**로 제어한다 (재빌드 불필요, `Cache::CrashPoint`).  
- WAL 세그먼트 파일(테스트 prefix 아래의 `redo.*`)은 테스트 종료 시 삭제하지 않는다 — WAL만 지우면 아직 DB에 반영되지 않은 이미지의 유일한 사본이 사라질 수 있다. 새 노드의 append는 DB에서 로드한 lastLsn보다 크게 발급하도록 보완했지만, 삭제한 미반영 변경을 복구해주지는 않는다.

__실행 방법__ (Windows 명령 프롬프트 `cmd.exe`):

빌드한 `MainServer.exe`와 종속 DLL이 있는 출력 디렉터리에서 실행한다. 실제 출력 위치는 빌드 설정에서 확인한다. 아래 명령은 [main.cpp](../../MainServer/main.cpp)와 [CacheDurabilityTest.ixx](../../MainServer/CacheDurabilityTest.ixx)의 모드 분기를 따른다. 기록된 실행 결과는 아래 스크린샷의 측정 당시 결과다.

이 테스트는 실제 DB의 캐릭터 19 인벤토리에 아이템 77을 추가·정리한다. 해당 데이터와 DB 접속 설정이 준비된 테스트 환경을 사용한다. 두 단계의 작업 디렉터리와 DB를 유지하고, 상대경로 `wal/cache-durable/redo.*`를 삭제하지 않는다.

1단계는 캐시와 WAL에 변경을 반영한 뒤, DB flush 전에 abort한다.

```bat
set TEST_BAZAAR=
set TEST_CACHE=
set TEST_CACHE_DURABLE=1
set CRASH_VERIFY=
set CRASH_POINT=WAL_DIRTY
.\MainServer.exe
```

1단계의 abort 후에는 DB나 WAL을 정리하지 않고 2단계를 실행한다.

```bat
set CRASH_POINT=
set CRASH_VERIFY=1
.\MainServer.exe
```

복구 결과를 확인한 뒤 일반 서버 기동으로 돌아갈 때는 `set TEST_CACHE_DURABLE=`와 `set CRASH_VERIFY=`로 이 셸의 테스트 모드를 해제한다.

## 4. 시나리오

1단계에서 인벤토리에 아이템을 추가(qty=5)한다. 이 시점에 캐시와 WAL에는 반영되지만, write-back 주기(30초)에는 한참 못 미쳐 **DB에는 아직 반영되지 않은 상태**에서 `CrashPoint("WAL_DIRTY")`로 프로세스를 abort시킨다.  
2단계는 같은 WAL 파일을 그대로 둔 채 재기동한다. `Cache::Initializer`를 생성할 때 WAL을 replay하고 `Start()`에서 "DB에 반영된 적 없는(lsn > blob.lastLsn) 최신 이미지"를 캐시에 되살리고, 이어서 조회로 수량이 살아있는지 확인한다.   
이후 노드를 한 번 더 띄워 같은 WAL을 재복구시켜, 이번엔 direct flush로 DB의 `lastLsn`이 레코드를 따라잡아 restore가 스킵되고 수량이 그대로인지(멱등성) 확인한다.  

## 5. 결과

![이미지 로드 실패](../../images/CacheDurabilityTest1.png)
> 1단계: 이전 실행 잔재(qty=5)를 정상 경로로 정리한 뒤 재차 ADD 반영 → `WAL_DIRTY` 크래시 포인트에서 abort.  
> DB flush 전이므로 이 시점 DB에는 해당 변경이 없다.

![이미지 로드 실패](../../images/CacheDurabilityTest2.png)
> 2단계: 재기동 시 WAL Replay가 flush 전 변경(qty=5)을 캐시에 복원 — **유실 없음**.  
> 이어서 재복구를 한 번 더 수행해도 수량이 그대로 유지됨 — **복구 멱등성 확인**.

| 검증 항목 | 결과 |
|---|---|
| flush 전 크래시 → 변경 유실 여부 | 유실 없음 (WAL 복구로 qty=5 생존) |
| 복구 반복 시 중복 적용 여부 | 중복 없음 (dbLSN이 레코드를 따라잡으면 restore 스킵) |

## 6. WAL 통합 테스트 (Google Test)

WAL 자체의 견고성은 실제 세그먼트 파일을 쓰고 읽는 `IntegrationTests/BaseLib/WAL.cpp`에서 별도로 검증한다.

| 테스트 | 검증 내용 |
|---|---|
| `Init` | 레코드 하나를 기록하고 파일 바이트를 직접 읽어 헤더, payload가 정확히 직렬화되는지 확인 |
| `Replay` | 100개 레코드 기록 → 재오픈 시 순서대로 전부 replay되는지 확인 |
| `Segment` | 세그먼트 LIMIT 도달 시 회전(rotation)하고, 재시작 후 마지막 세그먼트의 이어쓰기가 정확한 offset에서 재개되는지 확인 |
| `CorruptedCrcRecovery` | 마지막 레코드의 payload 1바이트를 손상시킨 뒤 replay가 그 레코드 직전까지만 복구하고 파일을 해당 지점으로 truncate하는지 확인 |
| `TruncateAndAppend` | 헤더 크기 미만의 torn tail(쓰다 만 꼬리)을 흉내낸 뒤, 절단 후 이어쓰기가 빈틈없이 이어지고 재기동 시 전부 replay되는지 확인 |
| `MultiTypeDispatch` | 서로 다른 타입(A/B) 레코드를 교차 기록 후, replay에서 타입별로 정확히 분기되고 레코드 검증되는지 확인 |
| `TruncateBefore` | 경계(boundary) 이전 세그먼트만 삭제되는지, 활성 세그먼트는 경계와 무관하게 항상 보존되는지, truncate 후 이어쓰기, 재기동 replay가 정상 동작하는지 확인 |

## 7. 참고
- [CacheDurabilityTest.ixx](../../MainServer/CacheDurabilityTest.ixx)
- [WAL.cpp (Google Test)](../../IntegrationTests/BaseLib/WAL.cpp)

# 메모리 검사 — ASan 오류 검사와 CRT Debug Heap 누수 검사

## 1. 개요
**요약.** 메모리 접근 오류는 AddressSanitizer(ASan) 빌드로, 메모리 누수는 MSVC의 CRT Debug Heap으로 검사한 기록이다.  
**현재 상태.** ASan 결과는 2026년 7월, 누수 검사는 2026년 12월 당시 코드 기준이다. 두 검사 모두 수행한 시나리오의 결과이며 장시간 안정성을 검증한 것은 아니다. 현재 종료 순서는 Graceful Shutdown 설계 문서를 따른다.  

| 검사 | 도구 | 확인하는 문제 | 결과 |
|---|---|---|---|
| 메모리 접근 오류 | MSVC AddressSanitizer | 해제 후 사용, 버퍼 오버플로우, 이중 해제 | 2,000명 부하·종료·단위 테스트에서 오류 리포트 없음 |
| 메모리 누수 | CRT Debug Heap (`crtdbg.h`) | 프로세스 종료 시점에 해제되지 않은 CRT 힙 블록 | 종료 처리에서 해제하지 않던 블록 3종을 고친 뒤 더미 0명·5,000명 종료에서 누수 보고 없음 |

MSVC의 ASan은 LeakSanitizer를 지원하지 않아 누수를 자동으로 보고하지 못한다. 처음에는 ASan 종료 통계의 size class별 `inuse`를 실행별로 비교했지만, quarantine 잔여와 고정 풀이 섞여 절대값으로 누수를 판정할 수 없었다. 그래서 누수는 미해제 블록을 하나씩 보고하는 CRT Debug Heap 검사로 바꿨다.

## 2. ASan 메모리 오류 검사

AddressSanitizer(ASan)는 버퍼 오버플로우, 해제 후 사용, 이중 해제 같은 메모리 오류를 잡는 컴파일러 기반 도구다. 오버헤드가 커서 테스트 빌드에서만 쓴다.  

```powershell
# ASan 런타임 DLL 경로
$env:PATH = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC\<버전>\bin\Hostx64\x64;$env:PATH"

# 파이프 경유 시 한글 깨짐 방지
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8

# 정상 종료 시 할당 통계(malloc 호출 수 등)를 추가로 찍는 옵션
$env:ASAN_OPTIONS = "atexit=1"

.\MainServer.exe *>&1 | Tee-Object asan_run.log
```
powershell에서 위 명령을 통해 asan 결과를 수집한다.  

> ASan 테스트 중 발견한 종료 관련 버그는 Graceful Shutdown 설계 문서에 정리해놓았다. (일부는 ASan이, 일부는 종료 로그가 잡았다.)  

### 시나리오별 결과

| 시나리오 | malloc 호출 수 | ASan 에러 리포트 |
|---|---|---|
| 서버 실행 후 1분 뒤 종료 | 0.76M | 없음 |
| 더미 2,000명 접속 1분 후 종료 | 5.10M | 없음 |
| 더미 2,000명 접속 10분 후 종료 | 14.52M | 없음 |
| 단위 테스트 43개 / 9개 suite (전부 통과) | 0.12M | 없음 |

에러 리포트는 heap-use-after-free, heap-buffer-overflow, access-violation을 기준으로 확인했다. 해당 시나리오에서는 앞서 수정한 소멸 순서 UAF·null deref의 재발을 관측하지 않았다.

멀티스레드 단위 테스트(`MPMCQueue` Race 테스트(당시 `LockFreeQueue.*Race`), `TripleBuffer.ReaderRace/WriterReaderRace`, `FixedObjectPool.MultiThreadSafe`, `CachedClock` 테스트(당시 `NetTimer`))도 해당 조건에서 통과했다. ASan은 data race를 검출하지 않으므로 동시성의 정확성 전체를 보장하지 않는다.

> gtest를 NuGet → vcpkg로 이전. (nuget 패키지는 플랫폼 도구집합이 vs2017 버전이라 빌드가 안 됨.)

## 3. CRT Debug Heap 누수 검사

### 검사 방식

Debug x64 [MainServer](../../../MainServer/main.cpp)는 서버 실행과 종료를 맡은 `RunServer()`가 반환한 뒤 `_CrtSetDbgFlag`로 `_CRTDBG_LEAK_CHECK_DF`를 켠다. CRT는 정적 객체 소멸까지 끝난 프로세스 종료 시점에 남은 블록을 표준 오류와 디버그 출력으로 보고한다. 남은 블록이 없으면 `[MainServer] Normal shutdown complete.` 뒤에 아무것도 출력되지 않는다. [CRT 라이브러리로 메모리 누수 찾기](https://learn.microsoft.com/ko-kr/cpp/c-runtime-library/find-memory-leaks-using-the-crt-library)

`main` 안에서 `_CrtDumpMemoryLeaks()`를 직접 호출하면 아이템·스킬 데이터와 MySQL Connector 드라이버 같은 정적 저장소가 아직 살아 있어 누수가 아닌 블록까지 보고된다. MySQL Connector만 초기화한 단독 프로그램에서 직접 호출은 블록 64개를 보고했고, 종료 시점 자동 검사는 보고하지 않았다.

### 발견하고 수정한 미해제 블록

| 보고된 블록 | 원인 | 조치 |
|---|---|---|
| Context마다 32,815B×2, 847B, 16B×2 | `ClientContextPool`이 `ClientContext` 15,000개를 만들고 해제하지 않음 | 풀이 모든 Context를 `unique_ptr`로 소유 |
| 64B | `OverlappedExPool`이 반납 목록에 있던 Accept 버퍼만 해제 | 모든 Accept 버퍼를 `unique_ptr`로 소유 |
| 40B×4 | Windows 스레드용 libevent 전역 잠금 | `RunServer()` 반환 뒤 `libevent_global_shutdown()` 호출 |

세 항목 모두 서버 시작 때 정해진 수만큼 한 번 만들고 종료 처리에서 해제하지 않은 블록이다. Context와 Accept 버퍼는 풀에서 재사용되고 libevent 잠금은 프로세스당 한 번 만들어지므로, 운영 중 할당이 쌓이는 누수는 아니었다.

### 결과

| 시나리오 (Debug x64) | 종료 | CRT 누수 보고 |
|---|---|---|
| 클라이언트 없이 종료 | 정상 종료 | 없음 |
| 더미 5,000명 접속 상태에서 종료 | 정상 종료 | 없음 |

## 4. 한계
- 수행 시간 한계: 수행한 ASan 테스트는 최대 10분이고 누수 검사는 종료 시점 1회다. 수 시간 단위의 느린 문제나 미실행 경로는 별도 장시간 런으로 확인해야 한다.
- 성능 측정 불가: ASan과 Debug 빌드는 오버헤드가 커서, 실부하의 메모리 성능 지표는 Release 빌드에서 따로 측정해야 한다.
- data race 미탐지: ASan은 스레드 경쟁을 못 잡는다. 검증하려면 TSAN이 필요하나 MSVC/Windows 미지원 → clang/Linux 빌드가 있어야 한다.

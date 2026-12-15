# 테스트·트러블슈팅 기록

자료구조의 경계 조건과 동시 접근, DB 연동, 서버를 강제 종료한 뒤의 복구를 나눠 테스트했다. 각 문서는 측정 당시의 코드와 환경을 기준으로 한 기록이다.

## 검증 방식

| 검증 방식 | 확인한 내용과 기록 |
|---|---|
| 단위 테스트 (Google Test) | 외부 자원 없이 큐·버퍼·객체풀의 경계 조건과 동시 접근, 큐 포화·종료 처리를 확인했다. [자료구조·네트워크·게임 로직 단위 테스트 코드](../../UnitTests) |
| 통합 테스트 (Google Test) | 파일 시스템·DB와 연동하는 WAL 손상 복구, DurableLogger 재생, ProfileCache의 DB 반영을 확인했다. DB 테스트는 `GAME_TEST_DATABASE=1`일 때만 실행한다. [외부 연동 통합 테스트 코드](../../IntegrationTests) |
| 마이크로 벤치마크 (Google Benchmark) | [작업 큐의 대기 방식·용량별 처리량 비교](Benchmark_WorkerQueue.md), [Triple Buffer의 spin 제한·yield 적용 비교](Benchmark_TripleBuffer.md), [WAL의 fsync 주기·writer 수별 처리량 비교](Benchmark_WAL.md)를 통해 정책을 검토했다 |
| 크래시 주입 | [DB 저장 전 WAL 복구](CacheDurabilityTest.md), [아이템 배송 반영 후·DB 저장 후 복구](BazaarTest.md)를 확인했다. 지정한 지점에서 프로세스를 강제 종료하고, 재기동 후 아이템 수량과 중복 지급 여부를 검사했다 |
| 통합 테스트 | 실제 DB를 연결해 [캐시 조회·변경·flush·LRU 퇴출](CacheLib_Test.md), [거래소 구매·배송·정산과 동시 구매 경합](BazaarTest.md)을 검증했다 |

## 부하 테스트와 메모리 검사

| 테스트 | 결과와 조건 |
|---|---|
| [1,000명 접속 실패에서 5,000명 재측정까지의 부하 테스트](DummyTest.md) | i5-14400F, 게임 Zone 4개. 서버·DB·더미·모니터링을 같은 PC에서 실행한 loopback 시험이다. 접속·동작은 확인했지만 더미의 목표 액션 20Hz는 완전히 유지하지 못했다 |
| [2,000명 밀집도·이동량별 Zone 틱 처리 시간 측정](Benchmark_ZoneTick.md) | 2,000명, 분산/밀집과 이동량을 바꾼 8조건에서 각각 1,200틱 측정. 50ms 초과는 없었다. 입력 대기·실제 네트워크 전송·여러 Zone 동시 실행은 제외했다 |
| [ASan 메모리 오류 검사와 MSVC의 CRT Debug Heap 누수 검사](ASAN.md) | ASan 빌드의 2,000명 부하·종료·단위 테스트에서 메모리 오류가 보고되지 않았다. CRT Debug Heap으로 찾은 미해제 블록 3종을 고친 뒤 더미 5,000명 종료에서 누수 보고가 없었다 |

- **CPU 프로파일링**: 5,000명 더미테스트 환경에서 CPU 사용 비용을 분석했으며, 월드 스냅샷 전파의 `WSASend` 경로에 비용이 집중됐다. [측정 결과와 호출 경로](DummyTest.md)
- **초기 실패 원인**: 1,000명 접속 실패를 처음에는 서버 CPU 부족으로 추정했지만, Zero Window 관찰 뒤 단일 스레드 더미의 수신 지연으로 원인을 수정했다. 부하 생성기 변경과 이전 CPU의 결과는 [초기 시험](DummyTest.md)에 정리했다.

## 트러블슈팅

1. 기대 동작과 실제 동작을 비교해 재현 조건을 찾는다.
2. 생산 스레드 → 큐·버퍼 → 소비·반납 경로를 따라 원인을 좁힌다. 근거가 부족하면 로그, 호출 스택, 스레드 상태를 확인한다.
3. 수정 후 같은 조건에서 재현 여부와 관련 경계 조건을 확인한다.

- [SessionManager 데드락](SessionManagerDeadLock.md): SpinLock을 잡은 상태에서 같은 락을 다시 잡는 호출이 있었다. Context를 조회한 뒤 내부 작업은 NetHandler에서 처리하도록 옮겼다.
- [MPMC Queue 무한 대기](LockFreeQueueDebug.md): 스레드 상태와 호출 스택을 따라가며 pop 이후 슬롯 sequence를 잘못 갱신한 부분을 찾았다.
- [메모리 가시성 오류](MemoryOrderDebug.md): 두 atomic을 교차 확인하는 코드에서 acquire/release만으로는 필요한 순서를 보장하지 못했다. seq_cst로 수정했다.
- [더미 테스트 연결 끊김](DummyTestDebug.md): 부하 테스트 중 간헐적으로 발생한 TCP 연결 끊김의 원인을 분석했다.

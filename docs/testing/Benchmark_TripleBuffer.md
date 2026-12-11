# Triple Buffer Benchmark

## 1. 개요

**요약.** `TripleBuffer::Write()`의 busy-spin 제한값과 `yield` 적용이 처리량에 미치는 영향을 측정한 벤치마크다.  
**현재 상태.** `Write()`는 CAS에 12회 연속 실패하면 그때부터 실패할 때마다 `yield`한다.  
Triple Buffer의 reader는 최신 snapshot을 반영할 때 `0x8000` 비트를 획득한 뒤 `back1`과 `back2`를 교환한다. 이 짧은 구간에 reader가 선점되면 writer는 reader가 다시 실행될 때까지 CAS를 반복한다. 정상적인 짧은 경합은 spin으로 처리하되, 스케줄링 지연으로 길어진 경합에서는 CPU를 계속 소모하지 않도록 일정 횟수 이후 `std::this_thread::yield()`를 호출한다.

## 2. 벤치마크 시나리오

두 벤치마크 모두 **writer 스레드 1개로 고정**하고, reader 스레드 수만 1~4개로 바꿨다. 각 조건은 최소 3초 동안 실행했다. Snapshot은 포인터로 교환하므로, 측정 대상은 atomic flag와 포인터 교환에 걸리는 경합이다.

### Spin 분포

`TripleBufferSpinCounter`는 `yield` 없이 writer가 권한을 얻을 때까지 수행한 CAS 실패 횟수를 반환한다. 경합이 없었던 write는 제외하고, 경합이 발생한 write의 spin 횟수에 대해 p95, p99, 최댓값을 계산한다.  
percentile은 함수 내부의 raw write 표본을 대상으로 한 번만 계산한다. 

### Throughput

다음 두 구현을 같은 reader 수에서 비교한다.  
- Busy-spin: 제한 없이 CAS를 반복하는 `TripleBufferSpinCounter`
- Yield: CAS가 12회 연속 실패하면 `yield`하는 `Base::TripleBuffer`

두 구현의 writer 처리량(`writes/s`)과 전체 reader 처리량(`reads/s`)을 비교한다.

## 3. Spin 결과

전체 측정 결과: [TripleBufferSpin.txt](../../Benchmark/TripleBufferSpin.txt)

| Reader 수 | 경합 발생 write | spin p95 | spin p99 | spin max |
|---:|---:|---:|---:|---:|
| 1 | 14.30% | 4 | 6 | 248,051 |
| 2 | 25.03% | 5 | 7 | 277,713 |
| 3 | 18.66% | 6 | 8 | 69,542 |
| 4 | 16.05% | 6 | 8 | 96,071 |

경합이 발생한 write의 spin p99는 모든 조건에서 8회 이하였다. 최댓값은 약 7만~28만 회였다.

> Reader가 `0x8000`을 잡은 상태에서 선점되면 writer의 spin이 길어질 수 있다. 이번 측정은 spin 횟수만 기록했다.

## 4. `maxSpin = 12` 선택

측정된 spin p99의 최댓값은 8이다. 여기에 50%의 여유를 둔 12회를 busy-spin 한도로 선택했다.

- 정상적인 짧은 경합은 대부분 yield 없이 완료된다.
- p99 이후에도 CAS를 4회 더 허용하므로 측정 오차와 실행 환경 변화에 대한 여유가 있다.
- 추가 CAS 4회의 비용은 일반적으로 `yield`나 컨텍스트 스위칭 비용보다 작다.
- 12회를 넘는 긴 경합에서는 CPU를 계속 태우는 것보다 다른 스레드에 실행 기회를 주는 편이 목적에 맞다.

현재 구현은 12번째 연속 실패에서 `yield`하고, 그 뒤에도 CAS가 실패할 때마다 다시 `yield`한다.

> 12회는 이 CPU와 Windows 스레드 배치에서 측정해 정한 값이다.

## 5. Throughput 결과

전체 측정 결과: [TripleBufferThroughput.txt](../../Benchmark/TripleBufferThroughput.txt)

| Reader 수 | Busy writes/s | Yield writes/s | Write 차이 | Busy reads/s | Yield reads/s | Read 차이 |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 15.56M | 14.34M | -7.8% | 1.97M | 1.89M | -3.9% |
| 2 | 15.30M | 8.49M | -44.5% | 1.36M | 2.44M | +79.8% |
| 3 | 6.77M | 6.85M | +1.2% | 2.70M | 2.20M | -18.6% |
| 4 | 5.82M | 5.98M | +2.8% | 2.65M | 2.51M | -5.1% |

두 구현 모두 reader가 늘수록 단일 writer의 쓰기 처리량이 감소했다. 전체 읽기 처리량은 reader 수가 늘어도 조건에 따라 오르거나 내렸다.

`yield`를 적용했을 때 쓰기 처리량은 reader 1~2개에서 더 낮았고, 3~4개에서는 busy-spin과 비슷했다. reader 3~4개에서 전체 읽기 처리량은 `yield` 쪽이 더 낮았다.

> 버퍼 교환 빈도와 스레드별 CPU 점유율은 따로 측정하지 않았다.

## 6. 한계

- 각 조건을 한 번씩 측정했으므로 수 퍼센트 수준의 차이는 실행 간 노이즈일 수 있다.
- thread affinity를 고정하지 않아 Windows scheduler의 core 배치 영향을 포함한다.
- 자연 발생한 경합만 측정했으며 reader 선점을 임계구역 안에서 강제로 주입하지 않았다.

## 7. 결론

제한 없는 busy-spin에서는 경합이 발생한 쓰기의 p99가 8회 이내였고, 최댓값은 277,713회였다. 짧은 경합에는 4회 여유를 둬 `maxSpin = 12`로 정했다. 긴 경합에서는 CAS가 12회 연속 실패한 시점부터 실패할 때마다 `yield()`를 호출해 연속 busy-spin을 제한한다.

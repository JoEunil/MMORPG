# Snapshot 구현

## 1. 개요
서버는 스냅샷으로 Zone의 캐릭터·몬스터 상태를 전파한다. 평소에는 Delta Snapshot으로 생성·변경·삭제(Add·Update·Remove)를 보내고, 5초 주기의 Full Snapshot으로 누락된 상태를 보정한다. 클라이언트는 이 정보를 받아 게임 화면을 갱신한다.

### 현재 처리 책임

- `ZoneState::Publish`가 Full·Delta·None을 받아 발행 순서를 조율한다.
- `ZoneSnapshotPublisher`가 스냅샷·전송 대상 목록을 발행하고, `ZoneSnapshotBuilder`와 두 DeltaTracker가 패킷을 조립한다.
- `BroadcastThreadPool`이 공유 Cell Chunk를 수신자별로 묶어 송신한다. 캐릭터·몬스터 저장소와 Tracker는 ZoneState가, Triple Buffer와 쓰기 슬롯은 Publisher가 소유한다.

## 2. Snapshot 종류

- **캐릭터·몬스터 Full Snapshot**: 5초마다 전송한다.
- **Delta Snapshot**: 캐릭터 Delta의 기본 주기는 50ms(20Hz)다. 몬스터 Delta는 Delta 주기 두 번에 한 번 구성한다.
- **`ActionResult`**: 시전·타격 이벤트가 발생할 때 보내며, 클라이언트는 스킬 연출에 사용한다.

`SessionSnapshot`은 Broadcast 워커가 수신자를 고를 때 사용하는 Cell별 세션 ID 목록이다. [Triple Buffer](TripleBuffer.md)로 Zone 워커와 공유한다.

캐릭터 Full Snapshot은 캐릭터당 43바이트다. Delta는 변경 필드 하나를 캐릭터 ID·필드 ID·필드 값으로 구성한 10바이트로 보내므로, 한 틱에 바뀐 필드가 4개 이하면 Full보다 작다.

## 3. 전파 규칙과 변경 기록

### 완료한 최적화와 검토 중인 크기 축소
- InternalID 최적화
	- 8바이트 → 4바이트 적용 완료 (재사용 없이 단조 증가, 상한 도달 시 발급 중단)
	- 2바이트까지 줄이려면 자원 할당/반납 정책 활용 필요
- Full Snapshot 이름 필드 제거
	- 적용 완료. 32바이트 charName을 profile_id(4) + version(4)로 대체했다.   
	  이름은 클라이언트가 profile_id로 별도 조회해 캐싱한다. (Profile 분리 리팩터링 기록 참고)   
- 예상 Snapshot 크기 (InternalID를 2바이트까지 줄였을 때)
	- Delta Field 1개: 8바이트
	- Full Field 1개: 41바이트

### 현재 AOI 전파 규칙
- AOI 진입·이탈과 리스폰은 Delta Add·Remove로 처리한다. Add는 기본값에서 생성 필드를 모아 패킷 전체를 수신한 뒤 적용하며, 기존 값이 0으로 바뀌는 Update는 생략하지 않는다.
- 대상의 Cell 이동은 이전 Cell의 Remove와 새 Cell의 Add로 기록하고, 기존처럼 송신 Cell별 Chunk를 AOI로 묶는다. 서버는 관찰자별 AOI 개체 목록을 비교하지 않는다.
- 클라이언트는 Add·Remove를 패킷 처리 동안 보류한다. 같은 InternalID에 둘 다 있으면 객체는 유지하고 Add의 생성 필드와 일반 Delta를 반영한다. 순서는 결과에 영향을 주지 않으며, 단독 Add·Remove만 생성·제거한다.
- 관찰자 자신의 Cell 이동에는 별도 진입·이탈 정보를 보내지 않는다. Delta는 관찰자의 현재 Cell 기준 3×3 Chunk만 전달하고, 새로 보이는 Cell의 대상은 다음 Full(5초)로 생성하며, 벗어난 Cell의 대상은 클라이언트 관찰 만료(15초)로 정리한다.
	- 처음 보는 대상의 Delta는 클라이언트가 무시하므로, 새로 보이는 Cell 안에서 움직이는 대상도 Full 이후부터 반영된다.
	- Cell(42m)이 화면 모서리 거리(약 23m)보다 커서, 잔상은 화면 밖에 남는다. 새 Cell은 관찰자에게서 최소 42m 떨어진 곳에서 시작하므로 화면에 들어오기까지 최소 약 2.5초가 걸리고, 그 전에 Full이 오지 않으면 화면 가장자리에서 늦게 나타날 수 있다.
- 일부 증분이 누락되면 다음 Full 또는 관찰 만료(15초)로 보정한다. 별도 ACK·재전송·유실 감지 경로는 두지 않는다.

__대역폭 계산 예시 — 이전 Full 1초 조건__
- 계산 조건

  - Zone당 1,000명, 5x5 Cell에 균등 분포 → Cell당 40명
  - 모든 유저가 Delta마다 2개 필드를 변경 → 유저당 20바이트
  - Full Field는 유저당 43바이트
  - 비교용 계산 조건: Delta 50ms, Full 1초. 현재 설정은 Full 5초이며 Add·Remove와 AOI 기준 전송의 비용은 아래 계산에 포함하지 않았다.
  - 패킷 헤더, Monster/ActionResult, TCP/IP 오버헤드를 제외한 Character payload만 계산

Zone 전체 전송량은 **각 수신 Cell에서 보는 송신 Cell의 payload × 그 수신 Cell의 유저 수**를 모든 Cell에 대해 합산해야 한다.
`20B × 9 × 40 × 40`은 수신 Cell 하나의 전송량이다. 따라서 모든 Cell이 9칸을 보는 모델에서 Zone 전체 전송량을 구하려면 Cell 25개를 모두 합산해야 한다.

모든 Cell이 9칸을 본다고 단순화하면 AOI Cell 수의 합은 `25 × 9 = 225`다.
현재 5x5 Grid는 경계에서 이웃 수가 줄어들므로 실제 합은 다음과 같다.

```
모서리 4개 × 4칸 + 가장자리 12개 × 6칸 + 내부 9개 × 9칸 = 169
```

- Delta (경계를 반영한 균등 분포 모델, 20회/초만 전송한다고 가정)

```
20B × Cell당 송신 유저 40명 × Cell당 수신 유저 40명 × AOI Cell 수 합 169
= 5,408,000 byte / broadcast / zone
× 20회/초 × 8 = 865,280,000 bit/sec → 약 865.28 Mbps / zone
```

- Full (경계를 반영한 균등 분포 모델, 비교용 1초 주기)

```
43B × 40명 × 40명 × 169
= 11,627,200 byte / broadcast / zone
× 1회/초 × 8 = 93,017,600 bit/sec → 약 93.02 Mbps / zone
```

__예상 bps(bit per second)__

| 균등 분포 모델 | Delta만 20회/초 | Full만 1회/초 | 두 전송량의 단순 합 |
|---|---|---|---|
| 모든 Cell이 9칸을 보는 단순화 (AOI 합 225) | 1,152 Mbps | 123.84 Mbps | 1,275.84 Mbps |
| 현재 5x5 Grid의 경계 반영 (AOI 합 169) | 865.28 Mbps | 93.02 Mbps | 958.30 Mbps |

단순 합은 Full 전송 시에도 Delta를 생략하지 않는다고 가정한 payload 예산이다.   
현재 `ZoneThread::WorkerFunc`가 Full·Delta 주기를 선택하고 `ZoneTickRunner`가 스냅샷 생성을 호출한다. Full을 선택한 틱에는 Delta를 생략한다.
아래는 이전 Full 1초 조건에서 지연 없이 Full 1회와 Delta 19회를 수행한다고 가정한 계산이다.

```
(5,408,000B × 19 + 11,627,200B × 1) × 8
= 915,033,600 bit/sec → 약 915.03 Mbps / zone
```

이 조건에서는 **Zone 하나의 Character payload만으로 1Gbps에 근접**한다.
동일한 1,000명 조건의 Zone 20개라면 Character payload는 약 **18.30Gbps**다.

Full을 3초 주기로 변경하는 가정이라면 Full 자체는 약 31.01Mbps/Zone이다. 이는 현재 설정이 아닌 별도 가정이며, Delta를 생략하는 횟수도 달라진다.

위 수치는 균등 분포·전원 2필드 변경을 가정한 이론값이며 실측 처리량이나 수용 인원을 뜻하지 않는다.  
실제 전송량은 Cell별 유저 쏠림, 변경 필드 수, 스냅샷 전송 빈도에 따라 달라지고, Monster/ActionResult·패킷 헤더·ACK/재전송 등 추가 비용도 발생한다.  
지원 인원은 대역폭뿐 아니라 CPU, Zone 틱 지연, 큐 drop을 함께 측정해 판단해야 한다.  

__작은 테스트 맵과 고밀도 조건__

시연 당시 계산 조건은 Zone 100×100, 전환 영역 포함 110×110, 5×5 Cell이었다.
AOI는 게임 시야에 맞춰 주변 3×3 Cell로 설정했다. 작은 맵에서 시야가 차지하는 비중이 크므로, 같은 Zone에 다수의 더미 유저를 배치하면 시야 내 관측 대상도 많아진다.  
위 대역폭은 이러한 작은 맵의 고밀도 조건을 유지한 계산이며, 일반적인 MMORPG의 전체 접속자 수에 그대로 적용할 수 있는 값은 아니다.  

같은 총인원을 더 넓은 맵에 분산하고 시야는 유지하면, 유저당 관측 대상이 줄어 전송량도 낮아질 수 있다.  
따라서 대역폭 수치를 낮추기 위해 시야를 축소하기보다, 실제 맵의 인구 밀도와 **시야 내 평균·최대 엔티티 수**, 상태 변경 빈도를 함께 제시해야 한다. 도시·보스전처럼 사람이 몰리는 구간은 별도 부하 조건으로 검증해야 한다.  
AOI 적용 전후 절감률과 맵 크기의 관계는 AOI 적용 리팩터링 기록에 정리했다.  

__Zone 처리 관련 주의점__
- Zone별 전용 스레드를 두고, 현재 설정에서는 Zone ID에 따라 지정 논리 CPU에 고정한다. 물리 코어 하나의 독점이 필수라는 뜻은 아니다.
- Zone 내부에서는 Cell 단위, AOI 범위 단위로 Skill, Hit, 상태 전파 처리
- Skill Hit 판정 시 AOI 범위 내 모든 유저를 참조해야 하므로 TPS 유지 관점에서 Zone Depth(유저 수) 제한 필요
- Zone 내부 TPS 한계와 AOI 처리 비용은 실제 테스트를 통해 측정 필요


## 4. 참고
- [ZoneState.cpp](../../../CoreLib/World/ZoneState.cpp)
- [ZoneSnapshotPublisher.cpp](../../../CoreLib/World/Snapshot/ZoneSnapshotPublisher.cpp)
- [CharacterDeltaTracker.cpp](../../../CoreLib/World/Snapshot/CharacterDeltaTracker.cpp) · [MonsterDeltaTracker.cpp](../../../CoreLib/World/Snapshot/MonsterDeltaTracker.cpp)
- [BroadcastThreadPool.cpp](../../../CoreLib/World/Snapshot/BroadcastThreadPool.cpp)
- [Packet.Types.ixx](../../../CoreLib/Packet/Packet.Types.ixx)

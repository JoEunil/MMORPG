# Snapshot 구현

## 1. 개요
**요약.** Zone의 캐릭터·몬스터 상태를 Delta와 Full Snapshot으로 전파하는 방식이다.  
**현재 상태.** 평소에는 Delta Snapshot으로 생성·변경·삭제(Add·Update·Remove)를 보내고, 5초 주기의 Full Snapshot으로 누락된 상태를 보정한다.

- `ZoneState::Publish`가 틱마다 Full·Delta·None 중 하나를 받아 캐릭터 → 몬스터 → Action 순서로 발행한다.
- `ZoneSnapshotPublisher`가 스냅샷과 전송 대상 목록을 발행하고, `ZoneSnapshotBuilder`와 캐릭터·몬스터 DeltaTracker가 패킷을 조립한다.
- `BroadcastThreadPool`이 공유 Cell Chunk를 수신자별로 묶어 송신한다.

## 2. Snapshot 종류

| 종류 | 주기 | 내용 |
|---|---|---|
| Full Snapshot | 5초 | 캐릭터·몬스터 전체 상태. 이 틱에는 Delta를 보내지 않는다 |
| 캐릭터 Delta | 50ms (20Hz) | 변경된 필드만 전송 |
| 몬스터 Delta | 100ms | Delta 주기 두 번에 한 번 |
| `ActionResult` | Full·Delta와 함께 | 시전·타격 이벤트. 클라이언트가 스킬 연출에 사용 |

캐릭터 Full은 캐릭터당 43바이트다. Delta는 변경 필드 하나를 캐릭터 ID(4)·필드 ID(2)·필드 값(4)으로 보내는 10바이트라, 한 틱에 바뀐 필드가 4개 이하면 Full보다 작다.

`SessionSnapshot`은 Broadcast 워커가 수신자를 고를 때 쓰는 Cell별 세션 ID 목록이며, [Triple Buffer](TripleBuffer.md)로 Zone 워커와 공유한다.

## 3. 전파 규칙

- **Cell 단위 공유.** 변경은 송신 Cell별 Chunk로 만들고, 수신자에게는 주변 3×3 Cell의 Chunk를 묶어 보낸다. 서버는 관찰자별 AOI 개체 목록을 비교하지 않는다.
- **대상의 Cell 이동.** 이전 Cell에 Remove, 새 Cell에 Add를 기록한다. 같은 패킷에 같은 InternalID의 Add와 Remove가 모두 있으면, 클라이언트는 객체를 유지하고 필드만 갱신한다. AOI 진입·이탈과 리스폰도 Add·Remove로 처리한다.
- **관찰자의 Cell 이동.** 별도 진입·이탈 정보를 보내지 않는다. 새로 보이는 Cell의 대상은 다음 Full에서 생성되고, 벗어난 Cell의 대상은 클라이언트의 관찰 만료(15초)로 정리된다. Cell(42m)이 화면 모서리 거리(약 23m)보다 커서 이 지연은 대부분 화면 밖에서 끝난다.
- **누락 보정.** 일부 Delta가 누락되면 다음 Full이나 관찰 만료로 보정한다. 별도 ACK·재전송 경로는 두지 않는다.

## 4. 패킷 크기 축소

- **InternalID.** 8바이트에서 4바이트로 줄였다. 재사용 없이 단조 증가하며 상한에 도달하면 발급을 멈춘다. 2바이트까지 줄이려면 ID 할당·반납 정책이 필요하다.
- **이름 필드 제거.** Full에 있던 32바이트 이름을 profile ID(4)와 version(4)으로 바꿨다. 이름은 클라이언트가 profile ID로 따로 조회해 캐싱한다. 과정은 [Profile 분리](../refactoring/Profile.md)에 정리했다.

## 5. 밀집도와 전송량

같은 Cell Chunk를 공유해도 실제 송신량은 수신자 수만큼 늘어난다. 맵과 시야가 고정된 상태에서 밀집도가 높아지면 관측 대상과 수신자가 함께 늘어, 전송량이 제곱에 가깝게 커질 수 있다.

테스트 맵은 Zone 100×100에 5×5 Cell로 작아서, 같은 Zone에 더미를 많이 넣으면 시야 안의 대상도 많아진다. 그래서 이 조건의 전송량은 일반적인 MMORPG의 접속자 규모에 그대로 적용할 수 없다. 같은 인원을 넓은 맵에 분산하면 유저당 관측 대상이 줄어든다. 수용 인원은 대역폭만이 아니라 시야 안의 평균·최대 엔티티 수, 상태 변경 빈도, CPU와 틱 지연을 함께 보고 판단해야 한다.

AOI 적용 전후의 전송량 계산 예시는 [AOI 적용 기록](../refactoring/AOI.md)에 정리했다.

## 6. 참고
- [ZoneState.cpp](../../CoreLib/World/ZoneState.cpp)
- [ZoneSnapshotPublisher.cpp](../../CoreLib/World/Snapshot/ZoneSnapshotPublisher.cpp)
- [CharacterDeltaTracker.cpp](../../CoreLib/World/Snapshot/CharacterDeltaTracker.cpp) · [MonsterDeltaTracker.cpp](../../CoreLib/World/Snapshot/MonsterDeltaTracker.cpp)
- [BroadcastThreadPool.cpp](../../CoreLib/World/Snapshot/BroadcastThreadPool.cpp)
- [Packet.Types.ixx](../../CoreLib/Packet/Packet.Types.ixx)

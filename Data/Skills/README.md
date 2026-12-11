# 스킬 데이터

플레이어는 `PlayerSkills.csv`·`PlayerSkillPhases.csv`, 몬스터는 `MonsterSkills.csv`·`MonsterSkillPhases.csv`를 사용한다. 두 카탈로그의 ID는 별개다. UTF-8 CSV이며 첫 행은 필드 이름이다.

- 기본 정보: `skillID,flags,mana,coolDown`. `skillID`는 0부터 중복·누락 없이 오름차순으로 정의한다.
- 단계 정보: `skillID,phaseIndex,tick,actionID,rangeType,radius,length,width,outerSideLength,innerSideLength,attack`. `skillID`는 같은 카탈로그의 기본 정보를 참조한다. `phaseIndex`는 각 스킬마다 0부터 순서대로 정의하며, 모든 스킬에 적어도 한 단계가 있어야 한다.
- `flags`: `0 = 없음`, `1 = 치명타`, `2 = 광역`, `3 = 치명타 + 광역`.
- `actionID`: `0 = Charging`, `1 = Hit`.
- `rangeType`: `0 = None`, `1 = Circle`, `2 = Rectangle`, `3 = VerticalSectors`, `4 = HorizontalSectors`, `5 = SquareRing`.
- 범위 치수는 유한한 음이 아닌 실수이며 사용하지 않는 필드는 0으로 둔다. None은 모든 치수가 0이고 Charging이어야 한다.

| 범위 | 사용하는 치수 | 의미 |
| --- | --- | --- |
| Circle | `radius > 0` | 원의 반지름 |
| Rectangle | `length > 0`, `width > 0` | 시전자 앞쪽 길이와 전체 폭 |
| VerticalSectors | `radius > 0` | 위·아래 고정 부채꼴: 30~150°, 210~330° |
| HorizontalSectors | `radius > 0` | 좌·우 고정 부채꼴: 330~30°, 150~210° |
| SquareRing | `outerSideLength > innerSideLength >= 0` | 중심 기준 바깥 정사각형에서 안쪽 정사각형을 제외한 영역 |

SquareRing은 방향과 무관하다. 바깥 경계는 포함하고 안쪽 경계는 제외하며, 안쪽 길이가 0이어도 정확한 중심점은 기존처럼 제외한다. 부채꼴 각도는 +X축 기준이다.

- `tick`은 직전 단계 처리 후 대기할 틱 수다. `mana`·`coolDown`·`attack`은 기존 서버 필드의 음이 아닌 정수다.

빌드하면 실행 파일 옆의 `Data/Skills`로 자동 복사된다. 서버는 스킬 카탈로그를 먼저 확정하고, 이후 몬스터 데이터를 로드할 때 스킬 참조를 검증한다. 수정은 재빌드·재시작 후 적용된다.

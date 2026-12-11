# Skill 구현

## 1. 개요
**요약.** 캐릭터와 몬스터의 스킬 시전, Phase별 판정, 범위 판정, 패링을 정리한다.  
**현재 상태.** 캐릭터는 Action 패킷으로, 몬스터는 AI가 스킬을 시전한다. 스킬 정의는 `Data/Skills`의 CSV에서 읽고, 판정은 Zone 워커의 `ZoneSkillProcessor`가 틱마다 처리한다.

## 2. 스킬 데이터

스킬마다 마나, 쿨다운, flag와 Phase 목록을 가진다. 스킬 정의는 `PlayerSkills.csv`·`MonsterSkills.csv`에, Phase 목록은 `PlayerSkillPhases.csv`·`MonsterSkillPhases.csv`에 둔다.

- **Phase.** 이전 Phase에서 기다릴 틱 수, 동작(`Charging` 준비 동작 / `Hit` 타격 판정), 판정 범위, 공격 배율을 가진다. 보스 스킬은 `Charging → Hit → Charging → Hit`처럼 여러 Phase를 이어서 판정한다.
- **범위.** 원형, 전방 직사각형, 위·아래 부채꼴, 좌·우 부채꼴, 사각 테두리 다섯 가지다.
- **Flag.** `AreaOfEffect`는 범위 안의 모든 대상을, 없으면 가장 가까운 한 대상을 친다. `Critical`은 피해를 두 배로 한다.

## 3. 시전과 진행

1. **시전.** 캐릭터는 스킬 슬롯과 조준 각도(0~360°)를 보낸다. 서버는 쿨다운과 마나를 확인한 뒤 마나를 차감하고 쿨다운을 시작한다. 없는 슬롯이나 스킬을 요청하면 치트로 기록한다.
2. **등록.** 시전한 스킬은 시전자가 있는 Cell의 활성 스킬 목록에 들어간다.
3. **진행.** 틱마다 쿨다운과 활성 스킬의 경과 틱을 늘리고, Phase의 대기 틱에 도달한 스킬을 처리한다. `Hit` Phase면 피격을 판정하고, Phase마다 ActionResult를 Cell에 기록해 클라이언트가 애니메이션과 이펙트를 재생하게 한다.
4. **종료.** 마지막 Phase를 처리했거나 시전자가 사라지거나 사망하면 목록에서 제거한다.

각 Phase는 처리 시점의 시전자 위치를 기준으로 판정하고, 시전자가 Cell을 옮겼으면 현재 위치의 Cell 주변을 검색한다. 방향은 처음 시전한 방향을 유지한다.

## 4. 피격 판정

- **판정 범위.** 시전자 Cell의 AOI에 속한 Cell들에서 대상을 찾는다. 캐릭터 스킬은 조준 각도로, 몬스터 스킬은 상하좌우 방향으로 범위를 계산한다.
- **단일 대상.** AOI 전체에서 범위 안에 있는 가장 가까운 대상 하나를 친다. 범위가 Cell 경계에 걸쳐도 대상은 하나다.
- **피해.** 시전자 공격력에 Phase의 공격 배율을 곱한다. 캐릭터가 맞을 때는 방어력을 적용한다. 몬스터를 처치한 캐릭터는 경험치를 받는다.
- **어그로.** 캐릭터의 공격에 맞은 몬스터는 공격자를 어그로 대상으로 정한다. 몬스터 AI는 [Monster 구현](Monster.md)에 정리했다.

## 5. 패링

캐릭터가 패링을 쓰면 5틱 동안 패링 상태가 되고, 60틱 쿨다운이 시작된다.

- 패링 상태에서 몬스터의 스킬에 맞으면 피해를 받지 않고 패링 상태가 끝난다. 패링 동작은 ActionResult로 전파한다.
- 단일 대상 공격은 대상이 패링하면 공격 전체가 끝난다. 범위 공격은 패링한 캐릭터만 피해를 막고, 나머지 대상에게는 그대로 적용된다.
- 예고 동작이 없는 몬스터의 기본 공격(스킬 0)은 패링할 수 없다.

## 6. 참고

- [Data.Skill.ixx](../../CoreLib/Data/Data.Skill.ixx)
- [SkillData.cpp](../../CoreLib/Data/SkillData.cpp)
- [SkillData_Range.cpp](../../CoreLib/Data/SkillData_Range.cpp)
- [ZoneSkillProcessor.cpp](../../CoreLib/World/Character/ZoneSkillProcessor.cpp)
- [CharacterParryProcessor.cpp](../../CoreLib/World/Character/CharacterParryProcessor.cpp)

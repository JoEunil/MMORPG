# Skill 구현

## 1. 개요
**요약.** 캐릭터와 몬스터의 스킬 시전, Phase(Ready/Hit), 범위 판정, 쿨다운 구현을 정리한다.  
**현재 상태.** 캐릭터는 Action 패킷으로, 몬스터는 Monster Data에 정의된 AI 동작으로 스킬을 시전한다. 보스 스킬은 여러 Phase를 순서대로 반복한다.

스킬 처리는 `ZoneSkillProcessor`가 맡고, ZoneState의 요청·틱 API를 통해 실행한다.

## 2. 구현 범위

스킬 사용 주체 및 대상은 다음과 같다.
- 몬스터 → 캐릭터
- 캐릭터 → 몬스터
즉, 몬스터와 캐릭터 간의 스킬 사용을 중심으로 한다.

스킬은 다음과 같은 프로세스로 구성된다:
__Phase/ Range__  
캐릭터는 __Action 패킷__ 입력을 기반으로 스킬을 사용하며,  
몬스터는 __Monster Data에 정의된 AI 동작__ 을 통해 스킬이 시전된다.  
스킬의 __준비 모션(캐스팅)__ 과 타격 모션을 분리하여 처리하기 위해 SkillPhase를 사용한다.
- Ready (준비 동작)
- Hit (타격 판정)

보스 몬스터의 경우 Ready → Hit → Ready → Hit와 같이 여러 Skill Phase가 순차적으로 구성된다.

__SkillSlot / CoolDown__  
스킬 입력은 SkillSlot으로 전달되며, 해당 슬롯의 스킬이 시전된다.
스킬 시전과 동시에 CoolDown이 시작되며, CoolDown은 틱 단위로 감소한다.

__Active Skill Queue__  
Action Packet으로 들어온 요청을 정의된 Phase 순서에 따라 처리하기 위해 ActiveSkill 큐를 사용한다.
각 Phase가 도달해야 하는 Tick에 도착하면 해당 동작(Ready, Hit)이 실행되고, 서버는 ActionResult 패킷을 전송한다.
클라이언트는 ActionResult 패킷을 통해 애니메이션, 이펙트를 재생한다.

__Hit 판정__  
```cpp
void ZoneSkillProcessor::ApplyHit(std::optional<std::reference_wrapper<CharacterState>> c, ActiveSkill& skill, int idx) {
    perfCollector->AddHitCnt(zoneID);
    const auto& skillData = skill.casterType == 0 ? Data::skillList[skill.skillId] : Data::monsterSkillList[skill.skillId];
    if (skill.casterType == 0)
        ApplyPlayerHit(c.value().get(), skill, skillData, idx);
    else
        ApplyMonsterHit(skill, skillData, idx);
}
```
스킬 Hit 판정은 스킬의 AOI(Area of Interest) 범위 내의 타겟을 순회하며 처리한다.
- 단일 대상 스킬: AOI의 Cell을 순회하며, 각 Cell에서 범위에 들어오는 첫 번째 타겟을 처리한 뒤 다음 Cell을 확인한다. 단, 몬스터의 단일 대상 공격이 패링되면 해당 공격의 탐색을 종료한다.
- AOE(Area of Effect) 스킬: 범위 내 모든 타겟에게 피격 처리
- 후보 수와 활성 스킬 수에 따라 비용이 커질 수 있는 경로다. 실제 최대 병목 여부는 프로파일링으로 확인해야 한다.
Monster AI 로직에 대한 추가 내용은 [Monster 구현 설명](Monster.md)을 참고한다.


## 3. 시연
![이미지 로드 실패](../../../images/SkillAOI.gif)
![이미지 로드 실패](../../../images/BossMonster.gif)
- 각 SkillPhase는 실행 시점의 시전자 위치를 기준으로 타격을 판정하고 이펙트를 전송한다. Cell을 이동했으면 현재 위치의 Cell 주변을 검색한다. 방향은 최초 시전 방향을 유지한다.
- dirtyBit 필드를 잘못 사용하여 몬스터 움직임 처리가 Delta Update에서 제대로 처리되지 못했다. 
- 보간 처리 때문에 이를 인지하지 못했다. (수정 완료)

## 4. 참고 

[Data.Skill.ixx](../../../CoreLib/Data/Data.Skill.ixx)  
[SkillData.cpp](../../../CoreLib/Data/SkillData.cpp)  
[SkillData_Range.cpp](../../../CoreLib/Data/SkillData_Range.cpp)  
[ZoneSkillProcessor.cpp](../../../CoreLib/World/Character/ZoneSkillProcessor.cpp)
[ZoneState.cpp](../../../CoreLib/World/ZoneState.cpp)

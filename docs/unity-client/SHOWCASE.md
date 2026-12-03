# AI-AGENT Unity 클라이언트 구현 작업

기존 2D MMORPG를 3D 쿼터뷰 클라이언트로 확장했습니다.

## 직접 만든 기반과 Agent에 맡긴 범위

서버와 기존 2D 클라이언트를 직접 설계·구현했습니다. 이후 3D 클라이언트 확장에 Agent를 활용했습니다.

### 직접 맡은 판단

- 서버 기능 안에서 구현할 목표와 우선순위 결정
- HUD·전투 표현의 비교 시안을 보고 적용 방향 선택
- 실제 게임에서 조작감과 기능 흐름을 확인하고 수정 요구 전달

### Agent에 맡긴 작업

- 기존 서버·ClientCore 연결 조사와 Unity 기능 구현
- 화면·재질·효과 개선, 코드 검토와 변경 동작 검증
- 직접 확인한 결과와 자동 검증 범위를 구분해 기록

## 실제 플레이로 확인하고 수정한 점

자동 검증을 통과해도 이동 보정과 공격 타이밍은 직접 플레이하며 확인해야 했습니다. 입력 후 기대 동작, 화면 위치와 크기를 구체적으로 전달하고 수정 뒤 다시 확인하는 방식으로 바꿨습니다.

최종 Windows 실행판에서 Agent가 가방의 철검 장착·해제, 포션 사용과 수량 변화, 거래소 목록과 수수료, 전방 스킬의 예고·차징·MP 차감을 관찰했고, 거래소·스킬·아이템 사용·몬스터 상호작용은 직접 플레이하며 확인했습니다.

이동의 미세한 끊김과 지연 환경별 조작감은 계속 실제 플레이 피드백이 필요한 부분입니다.

## 기존 구현과 달라진 점

### 기존 기능

![직접 구현한 2D Unity 클라이언트](../site/public/media/legacy/unity-client.png)

- 월드 진입
- 캐릭터 이동, 몬스터 전투, 스킬
- 채팅

### 추가·수정된 기능

![현재 3D 클라이언트의 전투와 몬스터 정보창](../site/public/media/releases/2026-11-14/monster-inspection.jpg)

추가된 기능

- 인벤토리·거래소, 아이템 사용
- 미니맵, 전체 지도에서 목적지 선택과 필드 길안내
- 패링, 몬스터 정보창

기존 기능 개선

- 2D 화면에서 3D 쿼터뷰로 전환
- 키보드 이동과 마우스 방향 조준

## 작업과 결과

### 전투와 필드

실제 플레이의 조작·전투·월드 이동을 기능별 화면으로 모았습니다.

### 가방과 거래

아이템 사용·장착과 거래소 흐름을 각각 한 결과로 정리했습니다.

### 월드와 콘텐츠

맵 편집·통행·서버 콘텐츠 공유를 묶었습니다.

## 선택한 방향을 결과로

기획·아트 비교 시안은 선택 기록입니다. 아래 이미지는 실제 게임 화면이 아닙니다.

![전투 표현의 두 방향을 비교한 선택 화면](../site/public/media/releases/2026-10-25/decision-support-combat.png)

![HUD의 미니맵·스킬·HP와 MP 표현을 비교한 시안](../site/public/media/releases/2026-10-26/hud-options-comparison.png)

## 참고 링크

- [게임 서버와 소스 저장소](https://github.com/JoEunil/MMORPG)
- [CodeExplorer — 코드 구조 탐색기](https://joeunil.github.io/MMORPG/reports/server-project-map.html)
- [서버 설계 자료](https://docs.google.com/presentation/d/1Sz7WlzlE4qYqyXO43ad0i0CYAFvzJMR2/edit)

## README 대표 이미지

![전방 스킬로 몬스터와 교전하는 실제 게임 화면](../site/public/media/releases/2026-11-04/free-aim-line-release.png)

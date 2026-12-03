# 현재 인계 — 저장소 경로 정리

## 대상과 범위
- Git 정본: C:/Users/joeun/Desktop/workspace/Game, 브랜치 master에서 로컬 변경 중. push·PR·배포·병합은 수행하지 않았다.
- Unity 프로젝트: ROOT/Resources/UnityClientProject. 기존 실행판 ROOT/Resources/UnityClient는 그대로 보존했다. 기존 2D 코드: ROOT/Resources/UnityScripts.
- ClientCore 원본: ROOT/ClientCore, Unity DLL: Resources/UnityClientProject/Assets/Plugins/ClientCore/ClientCore.dll. VS 솔루션·C++ 프로젝트·서버 소스 위치는 유지했다.
- 사이트: ROOT/docs/site/public, 도구: ROOT/docs/site/tools. 공개 URL /MMORPG/와 Pages 배포 조건은 유지한다.
- 공용 아트 원본·비교 자료: ROOT/Resources/ArtSource. Unity 프로젝트 내부 ArtSource는 해당 프로젝트 안에 유지한다.
- .codex 로컬 설정은 보존하고 Git 추적만 해제했다. 기존 ignore는 유지한다.

## 상태와 다음 행동
- 경로 의존성과 문서 링크를 갱신했다. 검증 범위·남은 제한은 [결과](history/2026-12-04-path-layout/RESULTS.md)를 따른다.
- 이번 작업은 폴더 정리다. 게임·서버를 시작하거나 입력·DB 변경을 수행하지 않았다. Unity Editor 실행·Player 빌드·실서버 검증은 미실행이다.
- 형제 체크아웃 Game-UnityClient, 기존 BAT·Slack 수신기·외부 설정은 이동하거나 갱신하지 않았다. 이 체크아웃을 사용하려면 새 프로젝트 경로를 선택해야 한다.
- 이전 개발 완료·PR #87의 기록은 [이전 인계](history/2026-12-04-path-layout/PREVIOUS_HANDOFF.md)에 보존한다. 과거 승인·실행 상태를 새 권한이나 현재 상태로 재사용하지 않는다.
- 다음 행동은 로컬 diff 검토다. 새 push·PR 게시 전 프로젝트 승인 절차를 따른다.

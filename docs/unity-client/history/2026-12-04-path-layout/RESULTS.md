# 저장소 경로 정리 — 2026-12-04

## 변경

대상은 `C:/Users/joeun/Desktop/workspace/Game`, 시작 브랜치는 `master`, 시작 작업 트리는 깨끗했다. 형제 체크아웃의 과거 인계와 실제 대상이 달라 현재 Git 상태를 기준으로 작업했다. 로컬 변경을 색인에 올려 이동 diff를 검토할 수 있게 했으며 커밋·push·PR·배포는 하지 않았다.

| 이전 경로 | 현재 경로 |
| --- | --- |
| `site/` | `docs/site/public/` |
| `tools/site/` | `docs/site/tools/` |
| `UnityClient/` | `Resources/UnityClientProject/` |
| `UnityScripts/` | `Resources/UnityScripts/` |
| 루트 `ArtSource/` | `Resources/ArtSource/` |
| `.codex/` | 로컬 위치 유지, Git 추적 해제 |

기존 `Resources/UnityClient/`는 실행판이므로 덮어쓰지 않고 소스 프로젝트를 구분했다. 저장소의 Resources는 Unity 프로젝트의 Assets/Resources와 다르며, 프로젝트 전체를 그 안에 넣어 자동 로드 대상으로 만든 것이 아니다. 기존 2D UnityScripts는 현행 ClientCore와 분리된 보존 코드로 유지하며 삭제하지 않았다.

사용자 후속 요청으로 루트 ArtSource도 Resources/ArtSource로 옮겼다. 전체 파일의 이동 전후 SHA256 및 비교 화면의 미디어 5개 참조를 확인했다. 해당 폴더의 렌더 스크립트는 Application.dataPath를 사용하므로 스크립트 저장 위치에 따른 추가 변경은 없다. Unity 프로젝트 내부 ArtSource는 별도 원본 묶음으로 기존 위치를 유지한다. 과거 작업 기록의 당시 경로 표기는 보존한다.

`.github/workflows`를 유지하고 Pages 트리거·생성 명령·Pages/PR 아티팩트 경로를 갱신했다. 배포 루트는 `docs/site/public`만 사용한다. Python 도구의 저장소 기준, README 이미지, 콘텐츠·미디어 링크, CodeExplorer 보고서 복사를 갱신했다. 공개 `/MMORPG/` 이하 URL은 동일하다. Linux에서는 저장소 상위 `docs` 경로를 내부 문서 유출로 오인하지 않도록 공개 출력 상대 경로를 검사한다.

Unity의 ignore 예외·생성물 제외, ClientCore DLL 빌드 도구, C06Peer 참조, 공용 CSV 경로, 맵·구역 exporter의 CoreLib 출력 경로, 캡처·후보 실행 도구와 현재 문서를 갱신했다. 프로젝트 내부 Assets 경로와 GUID, 기존 실행판, VS 솔루션·C++ 프로젝트·서버 코드 위치는 유지했다. C02 과거 전환 도구는 서로 다른 검증 해시를 가진 후보 루트를 명시적으로 받아 기존 서버 루트와 동일하면 거부한다. 오래된 고정 PID·해시를 가진 도구를 현재 서버 검증으로 실행하지 않았다.

과거 실행·승인·외부 BAT 경로는 당시 기록으로 보존했다. 작업한 체크아웃 외부의 Editor 등록·바탕화면 BAT·Slack 수신기 설정·형제 체크아웃은 이동하거나 갱신하지 않았다. 이전 인계는 [보존본](PREVIOUS_HANDOFF.md)에 있다.

## 사이트 빌드 및 링크 검사

- 이동 전후 `build.py --require-tour-media` 통과. 내장 HTML 링크·앵커·미디어·탐색 검사 통과.
- 공개 파일 233개의 상대 경로와 SHA256이 모두 동일했다. CodeExplorer 출력 URL도 `reports/server-project-map.html` 그대로다.
- 다른 작업 폴더에서 실행한 빌드 통과. preview ZIP의 233개 항목 경로·해시 일치, 도구 파일 제외 확인.
- POSIX·Windows 경로 객체로 공개 출력 허용·내부 docs 출력 차단 확인. 실제 Linux runner 및 원격 Pages 배포는 미실행.
- 저장소 Markdown·HTML 상대 참조 1,468개를 이동 전 대상과 대조해 경로 의미 보존 및 기존 존재 대상의 이동 후 존재를 확인했다. 기존부터 없는 과거 증거는 새 성공으로 간주하지 않았다.
- HTTP 미리보기 접속은 환경의 WinError 10013으로 차단됐다. 임시 서버는 정상 종료했다.

## 클라이언트 및 보존 검사

- ClientCore Release 빌드 통과, 경고·오류 0. DLL 배포본은 변경하지 않았다.
- C04Peer 빌드 통과, 경고·오류 0. C06Peer 빌드 통과, 오류 0이며 NuGet 취약점 정보 조회는 네트워크 제한으로 NU1900 경고가 발생했다.
- PowerShell 도구 전체 구문 검사와 수정한 JavaScript 구문 검사 통과. 상대 프로젝트 참조·CSV/서버 exporter 경로 계산, Unity 필수 파일 추적과 생성물 ignore 확인.
- 이동 대상 클라이언트 파일 1,953개와 로컬 Codex 설정 10개 모두 존재. 에셋·meta·Scene·Prefab·DLL 등 1,766개 내용이 동일하며 로컬 Codex 설정 10개도 SHA256 동일.
- VS 솔루션과 C++ 프로젝트 파일은 줄바꿈 정규화 기준 동일. 서버·ClientCore 소스 diff 없음.
- 기존 C02 SQL 검사는 현재 CacheLib/Config.h에서 QUERY_3를 찾지 못해 실패했다. HEAD의 이동 전 검사도 같은 소스를 대상으로 동일하게 실패했으며 이번 작업에서 쿼리나 검사를 변경해 통과시키지 않았다.
- Unity Editor 재열기·컴파일·PlayMode·실입력·실서버·Windows Player 빌드는 미실행. 게임·서버·DB를 조작하지 않았다.

내부 재현 자료는 ignore된 `artifacts/layout-before.json`, `artifacts/layout-integrity.json`, `artifacts/path-migration/site-before.json`에 있다. 경로 의존성 독립 읽기 검토 후 인계의 외부 체크아웃 혼동과 과거 C02 도구의 동일 루트 문제를 수정하고 재검토했다. 별도 수정 의견은 남지 않았다.

## 실제 Agent 실행

사이트 이동 구현 담당 신규 1회·Linux 경로 검사 수정 후속 1회, 경로 의존성 독립 검토 담당 신규 1회·수정 확인 후속 1회. 총 신규 2회·후속 2회이며 총괄 직접 작업·메시지는 활성화로 세지 않았다. 실제 토큰·비용은 N/A다.

## 사용 시 주의

Unity Hub 등에서 새 프로젝트 폴더 `Resources/UnityClientProject`를 선택한다. 외부 도구가 옛 루트 UnityClient를 고정 참조하면 해당 도구의 대상도 새 경로로 선택해야 한다. `.codex`는 현재 로컬에서 보존되지만 새 clone에는 포함되지 않는다. 이번 추적 해제는 과거 Git 이력을 지우지 않는다. 게시 전에는 기존 승인 절차를 적용한다.

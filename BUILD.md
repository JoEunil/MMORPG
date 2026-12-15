# 빌드 및 실행

## 1. 개발 환경

| 항목 | 버전 |
|---|---|
| Client Engine | Unity 6.0 |
| IDE | Visual Studio Community 2022 |
| OS | Windows 11 (x64), 25H2 |
| DB | MySQL 8.4.0 |
| Session Store | Redis 3.0.504 (Windows용 마지막 버전) |
| Game Server | C++20, Windows SDK 10.0 |
| Client Core | .NET Standard 2.0 |
| DummyClient | .NET 8.0 |
| Login | Node.js 22.14.0 |

> Redis Windows 빌드는 2016년 이후 업데이트가 없으며, 실서비스에서는 Linux 환경에서 운영하는 것이 일반적이다.

## 2. 외부 모듈

Visual Studio 2022의 C++ 데스크톱 개발 도구와 Windows SDK가 필요하다. 서버는 `External/`의 hiredis, spdlog, MySQL Connector/C++, nlohmann/json, libevent를 사용한다.

- libevent: `External/libevent/include`의 `2.1.12-stable` 헤더를 사용한다. `MainServer`와 `IntegrationTests`는 CMake로 빌드한 같은 버전의 `event.lib`를 `External/libevent/Debug` 또는 `External/libevent/Release`에서 링크한다. DLL은 `External/libevent/bin/Debug` 또는 `External/libevent/bin/Release`에서 출력 폴더로 복사한다. `.lib`와 `.dll`은 Git에 포함되어 있지 않으므로 해당 경로에 별도로 배치한다.
- C# NuGet: `ClientCore`와 `DummyClients`의 `Newtonsoft.Json`을 복원한다.
- vcpkg: 단위 테스트, 통합 테스트, 벤치마크는 각 프로젝트의 `vcpkg.json`에 선언한 의존성을 복원한다.
- x86 또는 Windows 8 이하 환경에서 빌드하려면 대상에 맞는 라이브러리 바이너리를 `External/`에 배치해야 한다.
- Linux 및 macOS 환경에서의 빌드는 지원하지 않는다.

## 3. 외부 인프라 설정

**DB**
- Host: localhost
- ID/PW: root / 1234

MySQL에 접속한 뒤 다음 SQL 파일을 순서대로 실행한다.

1. [`Resources/DB/init.sql`](Resources/DB/init.sql)로 데이터베이스와 테이블을 생성한다.
2. [`Resources/DB/procedure.sql`](Resources/DB/procedure.sql)로 저장 프로시저를 등록한다.

**인증 서버 (Redis)**
- `Program Files\redis-server.exe` 실행
- Host: 127.0.0.1, Port: 6379

**로그인 서버**

저장소 루트에서 아래 명령을 실행하거나 Visual Studio에서 로그인 서버를 실행한다. 접속 주소는 `localhost:3000`이다.

```powershell
cd Login
npm ci
npm start
```

**게임 서버**

게임 데이터는 프로젝트 최상위 `Data/`에 있다. 서버는 다음 두 방법 중 하나로 실행한다.

- `MainServer`를 빌드하고 실행한다.
- 기존 실행 파일인 `Resources/Release/MainServer.exe`를 실행한다. 이 경우 로그 경로가 달라지므로, 모니터링을 사용한다면 `Resources/monitoring/promtail-config.yaml`의 `path`를 `Resources/Release/logs/~~.log`로 바꾼다.

## 4. 모니터링 설정

1. Grafana, Loki, Promtail 설치
   - Grafana: https://grafana.com/grafana/download?edition=oss&platform=windows
   - Loki, Promtail: https://github.com/grafana/loki/releases (Assets에서 loki, promtail 다운로드)
2. `Resources/monitoring` 폴더의 `loki-config.yaml`과 `promtail-config.yaml` 수정
   - 파일 저장 경로를 로컬 환경에 맞게 수정
3. `loki.bat`, `promtail.bat` 순서대로 실행
   - bat, yaml 파일을 각각 loki, promtail 실행 파일과 같은 경로에 배치
4. `Resources/grafana.db`를 `C:\Program Files\GrafanaLabs\grafana\data`에 덮어쓰기
5. Grafana 실행
   - ID/PW: admin / admin

## 5. 계정 생성, 캐릭터 생성

1. 로그인 서버와 DB가 실행 중인 상태에서 `node Resources/monitoring/create_users.js`를 실행해 테스트 계정을 생성한다.
2. 계정을 만든 뒤 `Resources/DB/createCharacter.sql`을 한 번 실행해 테스트 캐릭터를 생성한다. 다시 실행하면 기존 캐릭터를 재사용하지 않고 새로 INSERT한다.

## 6. 실행 순서

DB → Redis → 로그인 서버 → 게임 서버

## 7. 클라이언트 테스트

**Dummy Client**
- `DummyClients/Program.cs`에서 접속자 수를 설정한 뒤 DummyClients를 실행한다.

**Unity Client**
- `Resources/UnityClient/UnityClient.exe`
- 현재 HEAD의 Profile 패킷 변경을 반영하지 않은 과거 데모 실행 파일이다. 최신 서버와의 시연에는 호환 클라이언트 갱신이 필요하다.

**기본 테스트 계정**
- ID: test1 ~ test5000 (`create_users.js` 기준)
- PW: 12345

## Unity 공용 CSV

- **에디터:** `Resources/UnityClientProject`를 그대로 열면 저장소 루트의 `Data/`를 읽는다.
- **Windows 실행판:** Unity 빌드가 CSV를 `.exe` 옆의 `Data/`에 복사한다. `Data/`도 실행 파일과 함께 배포하고, 서버와 같은 CSV와 폴더 구조를 유지한다.

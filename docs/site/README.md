# 공개 사이트

- `public/`: Pages에 올리는 CSS·미디어와 생성 HTML. 공개 주소의 `/MMORPG/` 이하 구조는 유지한다.
- `tools/`: 사이트 생성·검증과 미리보기 도구. 배포 아티팩트에는 포함하지 않는다.
- `content/`: 사이트 본문 원본 Markdown(`SHOWCASE.md`, `CONTENT_TOUR.md`, `portfolio/*.md`). 이미지 경로는 각 파일 위치에서 `public/media/`를 가리킨다.
- CodeExplorer 원본 보고서: `../../Resources/CodeExplorer/Reports/server-project-map.html`. 빌드 시 공개 출력의 `reports/server-project-map.html`로 복사한다.

저장소 루트에서 다음을 실행한다. 도구의 경로 기준은 실행 폴더가 아닌 스크립트 위치다.

```text
python docs/site/tools/build.py --require-tour-media
python docs/site/tools/preview.py --zip
python docs/site/tools/preview.py --serve
```

미리보기 주소는 `http://127.0.0.1:8000/MMORPG/`이며 ZIP은 루트의 `site-preview.zip`이다. 생성 HTML과 ZIP은 추적하지 않는다. `.github/workflows/pages.yml`은 `docs/site/**` 변경을 감지하고 `docs/site/public`만 아티팩트에 담는다. PR은 미리보기 아티팩트만 생성하며 master 배포 조건은 유지한다.

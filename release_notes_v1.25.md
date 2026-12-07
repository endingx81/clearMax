# clearMax v1.25 릴리스 노트

- **자동 업데이트 기능 추가**: 환경 설정 탭에 `[업데이트 확인]` 버튼을 추가하여 `https://ai-open.kr/programs/versions.json` 기반 최신 버전 확인, SHA-256 검증, 설치형(`Setup.exe --update`) 및 포터블(`.zip`) 자동 업데이트를 지원합니다.
- **비표준 설치일자(`InstallDate`) 자동 정규화**: Qt(`Wed Jan 28 11:16:29 2026`)나 `YYYY-MM-DD`, `MM/DD/YYYY`, `DD.MM.YYYY` 등 다양한 형식의 설치일자를 수집 단계에서 표준 `YYYYMMDD` 포맷으로 정규화하여, 모든 프로그램의 설치일자가 동일한 `YYYY-MM-DD` 형식으로 표시되고 정렬 시 최상단에 고정되지 않도록 개선했습니다. (파싱 불가 또는 빈 값은 레지스트리 키 수정 시각으로 자동 보정)

---

### 📦 배포 파일
- **단일 설치 파일**: `ClearMax_v1.25_Setup.exe` (EasyInstall v1.25)
- **무설치 포터블 압축 파일**: `clearMax_v1.25_Portable.zip`

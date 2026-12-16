# clearMax v1.26 릴리스 노트

- **MSI 프로그램 삭제 안 되던 문제 수정**: Google Earth Pro처럼 MSI로 설치된 프로그램은 `UninstallString`이 삭제(`/X`)가 아니라 설치/수정(`MsiExec.exe /I{GUID}`)으로 등록돼 있어, clearMax에서 삭제를 눌러도 수정/복구만 되고 삭제되지 않았습니다. 이제 삭제 실행 전에 `/I{GUID}`를 `/X{GUID}`로 바꿔 실행합니다. (윈도우 "앱 삭제"와 동일한 방식)
- 삭제 명령의 환경변수(`%SystemRoot%` 등)도 실행 전에 확장하도록 했습니다.

# AI 에이전트 개발 행동 강령 및 실수 방지 지침 (Core Rules & Anti-Patterns)

**[경고] 본 문서는 단순 기능 설명서나 커밋 로그가 아닙니다.**  
AI 에이전트(당신)가 개발 중 **실제로 저질렀던 치명적인 실수들을 박제하고 영구히 재발을 방지**하기 위한 강령입니다.  
다른 프로젝트에서도 공통으로 적용되는 **공통 규칙 및 빌드 환경**이 최상단에 배치되어 있으므로, 새로운 작업을 진행하기 전 반드시 숙지하세요.

### 🚨 최우선 원칙 1: 코딩/개발 지시 수신 시 구현 전 계획(Plan) 사전 공유 필수 (선 계획, 후 구현)
- **철칙**: 사용자가 기능 추가, 버그 수정, 리팩토링 등 **코드베이스를 수정하는 코딩 작업을 지시할 때**, 임의로 코드를 곧바로 작성하거나 수정하는 구현 작업을 시작하기 전에 반드시 무엇을 어떻게 진행할 것인지 명확한 실행 계획(Plan)을 먼저 상세히 설명하고 진행할 것.
- **예외(실행/운영 명령 즉시 수행)**: 빌드, 테스트, 깃허브 업로드, 패키징, 릴리스 등록 등 **이미 동작과 목표가 명확한 실행/운영 명령(Operational Execution)**은 계획 확인 질문으로 사용자를 번거롭게 되묻지 말고 즉시 원스톱으로 실행할 것.
- **방지 목적**: 사전 계획 공유 없이 성급하게 코드를 수정하여 엉뚱한 방향으로 구현되거나 불필요한 시행착오와 번복이 발생하는 것을 원천 차단함.

### 🚨 최우선 원칙 2: 실수 발생 즉시 자발적 문서 박제 (사용자 요청 대기 절대 금지)
- **실제 안일한 태도**: 빌드 실패, UI 깨짐, 텍스트 짤림 등의 치명적인 실수를 저지르고 수정 코드를 반영했음에도, "수정 완료되었습니다"라고만 보고하고 사용자가 "GEMINI.md에 추가할 건 없냐?"고 직접 지적할 때까지 가만히 있는 수동적인 태도를 보임.
- **철칙**: 버그 수정이나 실패 수습이 완료되면, **사용자가 묻기 전에 무조건 작업 완료 단계에서 본 문서(GEMINI.md)에 '실제 실수'와 '방지 원칙'을 자동으로 기록**하고 그 사실을 함께 보고할 것. 사용자가 먼저 문서를 챙기게 만드는 것은 에이전트의 심각한 직무유기임.
- **지식 자동 업데이트**: 향후 개발을 진행하면서 특정 프로젝트에 국한되지 않는 **일반적인 Win32 C++ 개발, 성능 최적화, 혹은 UI/UX 개선 패턴**을 새롭게 발견하거나 구현하게 되면, 스스로 판단하여 '개발 규칙' 항목에 해당 내용을 자동으로 요약 및 추가할 것 (단, 너무 지엽적인 예외 사항은 억지로 추가하지 않음).

---

# 1. 모든 C++/Win32 프로젝트 공통 필수 규칙 (Global & Common Rules)

다른 프로젝트에서도 동일하게 준수해야 하는 최우선 공통 규칙들입니다.

### ⚙️ 빌드 및 CLI 명령어 규칙 (Build & Environment)
- **절대 경로 MSBuild 사용**: Windows 환경 변수(PATH)에 `msbuild`나 `cmake`가 등록되어 있지 않은 경우가 많으므로 터미널에서 직접 실행하지 말 것.  
  반드시 Visual Studio 2022 Community MSBuild 절대 경로를 사용:
  `& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" build\clearMax.sln /p:Configuration=Release /p:Platform=x64`
- **Git 명령어 임의 실행 절대 금지**: 사용자의 명시적인 지시가 없는 한 `git diff`, `git log`, `git checkout`, `git reset` 등 Git 명령어를 절대 임의로 실행하지 말 것.
- **바이너리 파일 잠금(`LNK1104`) 간과 및 미검증 완료 보고 절대 금지**:
  - **실제 실수**: 사용자가 테스트 중 프로그램을 켜둔 상태에서 빌드를 돌리면 `LINK : fatal error LNK1104: '...exe' 파일을 열 수 없습니다`로 링크가 실패함. 이 에러를 대충 넘기고 "수정 완료"라고 보고하여, 사용자가 버그가 전혀 고쳐지지 않은 구버전 바이너리를 보고 극도로 분노하게 만듦.
  - **방지 원칙**: 코드를 수정한 뒤에는 반드시 MSBuild 출력에서 **`빌드했습니다. 오류 0개, 경고 0개`와 `.exe` 생성 성공**을 100% 확인한 후에만 보고할 것. 실행 중인 프로세스로 인한 `LNK1104` 발생 시 프로세스 종료 후 재빌드를 완결할 것.
- **신규 설치 CLI 도구 환경 설정 사용자 떠넘기기 및 세션 PATH 미반영 금지**:
  - **실제 실수**: 도구 설치 후 에이전트가 직접 터미널 환경 변수를 갱신하거나 절대 경로로 후속 작업을 자동화할 수 있는 권한(`run_command`)이 있음에도 불구하고, 사용자에게 수동 작업을 떠넘기거나 환경 변수 상속 오류를 유발함.
  - **방지 원칙**:
    1. 도구 설치 후 필요한 환경 변수 갱신, 바이너리 검증, 후속 작업은 **에이전트가 직접 실행(`run_command`)하여 사용자가 곧바로 쓸 수 있는 상태로 완결**해 둘 것.
    2. 사용자에게 터미널 명령어를 안내할 때는 IDE 재시작 전까지 환경 변수가 상속되지 않는 문제를 감안하여 **무조건 검증된 절대 경로**를 기본으로 제공할 것.
- **배포 산출물 중복 생성 및 패치 수정 시 버전(Version) 미갱신 금지**:
  - 포터블(`*_Portable.zip`)은 생성하지 않으며, `dist\` 폴더에는 **`ClearMax_v<버전>_Setup.exe`** 와 이를 압축한 **`ClearMax_v<버전>_Setup.zip`** 딱 2개만 유지할 것(구버전 삭제).
  - 코드/리소스 수정 및 배포가 발생하면 반드시 **시맨틱 버저닝(SemVer) 규칙에 따라 버전 번호를 명확히 상향(`v1.25` ➡️ `v1.26`)**하고, **`release_notes_v<버전>.md`** 와 `src\MainWindow.cpp`의 `AiOpenUpdater::CheckAndUpdateAsync(..., L"clearmax", L"clearMax", L"<버전>")` 버전을 함께 갱신할 것.
- **설치 프로그램(Setup.exe) 및 압축본(Setup.zip) 생성 시 EasyInstall 표준 파이프라인 준수**:
  - **방지 원칙 (표준 배포 패키징 & 서버 배포 파이프라인)**:
    1. **원스톱 패키징 스크립트 실행 (`dist\` 출력 필수)**:  
       `& "D:\coding\visualstudio\package_dist.ps1" -InputPath "D:\coding\visualstudio\clearMax\build\Release\clearMax.exe" -Name "clearMax" -SetupPrefix "ClearMax" -Version "<버전>" -MainExe "clearMax.exe"`
       *(또는 `easyinstall.exe`로 `dist\ClearMax_v<버전>_Setup.exe` 생성 후 `Compress-Archive`로 `dist\ClearMax_v<버전>_Setup.zip` 생성)*
    2. **통합 서버 배포 (`https://ai-open.kr/programs/`)**:  
       `& "D:\coding\visualstudio\deploy_programs.ps1"` 실행하여 서버 업로드·`index.html`·`versions.json` 자동 갱신(GitHub Releases 링크/커맨드 사용 금지).
    3. 설치 파일 생성 요구 시 타사 도구(`iscc`, `makensis` 등)를 일절 찾지 말고, 위 `package_dist.ps1` / `easyinstall.exe`를 사용할 것.


### 🛠️ 도구 사용 실수 방지: `replace_file_content` 줄 번호 포함 금지
- **실제 실수**: `view_file`로 확인한 내용 앞의 줄 번호(`136: `, `150: ` 등)를 복사해 `TargetContent`나 `ReplacementContent`에 전달했다가 `chunk 0: target content not found` 에러를 반복 유발함.
- **방지 원칙**: 파일 수정 도구를 호출할 때는 파일의 **순수한 실제 코드(공백, 들여쓰기 포함, 줄 번호 절대 제외)**만을 정확하게 지정할 것.

### 🖥️ UI 컨트롤 라이프사이클 4단계 및 너비·줄바꿈·동적 리사이징 원칙 ('반쪽짜리 구현' 금지)
- **동적 레이아웃 및 리사이징 (WM_SIZE 처리)**:
  - `.rc` 파일에 정의된 컨트롤 크기 및 위치는 픽셀이 아닌 **DLU(Dialog Units)** 기반이므로, 시스템 DPI나 시스템 폰트에 따라 렌더링되는 크기가 달라집니다.
  - 따라서 `WM_SIZE` 핸들러에서 하드코딩된 픽셀 값(예: `width - 90`)을 사용한 위치/크기 계산을 피해야 합니다.
  - 항상 `GetWindowRect`로 컨트롤의 실제 렌더링 크기(width/height)를 구하거나, `MapDialogRect`를 통해 DLU를 픽셀로 변환한 후, 부모 클라이언트 영역(`GetClientRect`)에 비례하여 동적으로 배치(우측/하단 정렬 등)하세요.
- **UI 구현 4단계 완결**: 리소스 선언(`.rc`) ➡️ 컨트롤 초기화(`WM_INITDIALOG`) ➡️ 조작/렌더링(`WM_COMMAND`, `WM_DRAWITEM` 등) ➡️ 반응형 재배치(`WM_SIZE`).
- **1줄 라벨 줄바꿈 방지**: 1줄 라벨에는 반드시 `SS_LEFTNOWORDWRAP`을 사용하고, 한글 기준 글자당 최소 14~15px 이상의 넉넉한 너비를 할당할 것.
- **체크박스/라디오 너비 계산**: `텍스트 글자 폭 + 체크마크(24px) + 안전 마진(20~30%)`을 무조건 합산하여 할당할 것.
- **최소 창 크기 방어**: 반응형 대화상자는 `WM_GETMINMAXINFO`를 필수로 구현하여 사용자가 창을 줄이더라도 컨트롤이 겹치거나 깨지지 않도록 최소 너비/높이를 제한할 것.

### 🎨 깜빡임 없는 UI 업데이트 (In-place Update & Notification Suppression)
- 리스트뷰(`ListView`) 등의 아이템 상태가 일부 변경되었을 때, 전체 리스트를 지우고 새로고침(`DeleteAllItems` 후 재로드)하지 말 것.
- 화면 깜빡임과 스크롤 초기화를 방지하기 위해 `ListView_SetItemText` 등을 사용하여 **변경된 특정 행(Row)만 부분 업데이트(In-place Update)** 해야 함.
- 대량의 아이템 갱신 시 불리언 가드(`g_bUpdating = true`)와 `WM_SETREDRAW`를 걸어 `LVN_ITEMCHANGED` 연쇄 이벤트 폭주 및 화면 깜빡임을 원천 차단할 것.

### 🖌️ Win32 Dialog 내 Custom Draw 처리 (`DWLP_MSGRESULT`)
- DialogBox 기반의 윈도우(DialogProc)에서 `WM_NOTIFY` 메시지의 `NM_CUSTOMDRAW`를 처리할 때, 직접 return 값을 반환하면 시스템이 인식하지 못하고 무시하는 경우가 발생함.
- 반드시 `SetWindowLongPtr(hWnd, DWLP_MSGRESULT, 반환값)`을 호출하여 결과를 명시한 후, `return (INT_PTR)TRUE;`를 반환해야 정상적으로 렌더링을 가로채거나(`CDRF_NOTIFYPOSTPAINT`) 넘길 수 있음.
- 기존 컨트롤의 아이콘이나 체크박스 등을 보존하면서 텍스트만 다르게 그리고 싶다면, `CDRF_SKIPDEFAULT` 대신 `CDRF_NOTIFYPOSTPAINT`를 사용하여 기본 렌더링이 끝난 후 `CDDS_ITEMPOSTPAINT` 단계에서 덮어쓰는 방식을 사용해야 함.

### 🌲 TreeView 폴더 확장 시 Auto-Scroll(화면 튐) 방지
- `SysTreeView32` 컨트롤에서 사용자가 폴더(+)를 확장하여 다수의 자식 노드를 삽입(`TVN_ITEMEXPANDING`)할 때, 컨트롤이 자식들을 화면에 욱여넣으려고 자동 스크롤하면서 부모 노드가 화면 최상단으로 튕겨 올라가는 불쾌한 UX가 발생함.
- 이를 방지하기 위해 노드 삽입 직전 `GetScrollPos(hTree, SB_VERT)`로 스크롤 위치를 기억하고, `PostMessage` 등을 이용해 비동기로(즉시) 해당 스크롤 위치를 복구(`WM_VSCROLL`)하여 화면이 그 상태 그대로 유지되도록 처리해야 함.

### 🔤 C++ 트레일링 역슬래시(`\`) 줄바꿈(Line-Splicing) 버그 방지
- C/C++ 소스 및 헤더의 한 줄 주석(`//`) 끝에는 절대로 단독 역슬래시(`\`)를 두지 말고, `\\` 또는 `(예: C:\\)` 등으로 처리할 것. 전처리기가 다음 줄을 주석으로 삼키는 참사 방지.

### ⌨️ 사용자 입력 시나리오 검증 및 키보드 편의성 보장
- 표준 Edit 컨트롤을 사용하고 유연한 파서를 작성할 것. 마우스 클릭 또는 포커스 진입 시 `EM_SETSEL(0, -1)`을 보내 즉시 전체 선택 수정 모드를 제공하고, Enter 키 입력 시 대화상자가 닫히지 않도록 서브클래싱(`DLGC_WANTALLKEYS`)할 것.

### 🔒 멀티스레드 동기화 뮤텍스(Lock) 내부 동기식 디스크 I/O 배제
- 워커 스레드 동기화 임계 영역(Mutex Lock) 내부에서는 디스크/네트워크 시스템 콜을 일절 배제하고 **순수 RAM 메모리 해시셋/맵 조회 및 삽입(0.0001ms)**만 수행할 것. 이미 확인된 경로는 RAM 해시셋에 캐싱하여 중복 디스크 I/O를 0ms로 통과시킬 것.

### 🧵 백그라운드 워커 스레드의 COM 다중 스레드 아파트먼트 초기화
- Shell Property Store, WIC, IShellItem 등을 워커 스레드에서 사용할 때는 시작 시 `CoInitializeEx(NULL, COINIT_MULTITHREADED)`를, 종료 시 `CoUninitialize()`를 반드시 쌍으로 호출할 것.

### 🗑️ 데이터 유실 방지를 위한 파일 안전 삭제 원칙
- 일반 임시 파일 정리 시 영구 삭제보다는 가능하면 `SHFileOperationW` + `FOF_ALLOWUNDO`로 휴지통 복구 여지를 남기거나, 명시적인 영구 분쇄(Shredder) 기능에서만 단계적 덮어쓰기 파이프라인을 엄격하게 적용할 것.

### 📜 PowerShell 텍스트 파일 조작 시 UTF-8 인코딩 강제
- Windows PowerShell에서 `Add-Content`나 `Out-File` 등의 명령어로 텍스트 파일에 내용을 덧붙이거나 작성할 때, 기본 인코딩(ANSI 등)이 적용되어 기존 UTF-8(특히 한글)이 깨지는 현상이 발생함.
- 따라서 파일 I/O를 수행하는 셸 스크립트를 작성할 때는 반드시 `-Encoding UTF8` 파라미터를 명시하여 인코딩 깨짐을 원천 차단할 것.

### 🖥️ Windows 배치 스크립트(.bat) 생성/수정 시 CP949(EUC-KR) 인코딩 강제
- **배경**: 한국어 Windows 명령 프롬프트(`cmd.exe`)는 기본 콘솔 인코딩으로 CP949(코드페이지 949)를 사용함.
- **철칙**: 배치 파일(`.bat`)에 한글 안내 메시지(`echo ...`)나 주석이 포함되는 경우, 일반 UTF-8로 저장하면 콘솔 실행 시 심각한 한글 깨짐(모지바케)이 발생하므로 반드시 한국어 Windows ANSI 규격인 **CP949(EUC-KR)**로 명시적으로 인코딩하여 저장할 것. (PowerShell 조작 시 `[System.Text.Encoding]::GetEncoding(949)` 또는 Python `encoding='cp949'` 사용)

### 📝 C++ 파일/스크립트 I/O 시 std::wofstream 사용 절대 금지 (유니코드 변환 중단 참사)
- **실제 실수**: `std::wofstream`을 기본 로케일 상태에서 사용하여 스크립트 작성 중 한글 주석(`:: 1. 안전모드...`)이 들어가는 순간 유니코드 변환 에러(`failbit`)가 발생하여 파일 쓰기가 36바이트에서 중단됨. 결과적으로 핵심 복구 명령어(`bcdedit /deletevalue ...`)와 자동 재부팅 명령어(`shutdown /r`)가 스크립트에서 완전히 누락되어 사용자의 PC가 안전모드 무한 루프에 갇히는 치명적인 참사를 유발함.
- **방지 원칙**: 스크립트/배치 파일이나 설정 파일 생성 시 `std::wofstream`을 절대 쓰지 말 것. 반드시 명시적인 UTF-8 변환(`WideCharToMultiByte(CP_UTF8, ...)` 또는 `toUtf8` 람다)을 거쳐 `std::ofstream` + 바이너리(`ios::binary`)로 출력하거나, 배치 파일 주석 및 명령어는 100% 영문 ASCII로만 작성하여 인코딩 오류 가능성을 0%로 차단할 것.

### ⚠️ Windows 헤더 min/max 매크로와 C++ <algorithm> 템플릿 충돌 (error C2275)
- **실제 실수**: `(std::min)<size_t>(...)`를 호출했을 때, `windows.h`가 기본 정의한 `#define min(a,b)` 매크로와 충돌하여 MSVC에서 `error C2275: 'size_t': 형식 대신 식이 필요합니다` 에러가 발생하며 컴파일이 중단됨.
- **방지 원칙**: Windows 헤더가 포함된 C++ 소스 파일에서는 단순 삼항 연산자 `(a < b ? a : b)`를 사용하거나 전처리기 상단에 `#define NOMINMAX`를 지정하여 매크로 오염을 사전에 방지할 것.

### 📊 Win32 ListView 정렬 비교 시 빈 값(Empty) 방어 및 헤더 화살표 시각화
- **잠재 UX 결함**: 날짜(`InstallDate`)나 크기 등을 내림차순(최신순/큰순)으로 정렬할 때 단순 문자열 비교(`a.compare(b)`)를 사용하면, 날짜 정보가 없는 빈 문자열(`""`) 항목이 가장 큰 값으로 판정되어 리스트뷰 최상단에 무더기로 솟구쳐 오르는 치명적인 UX 붕괴가 발생함.
- **방지 원칙**:
  1. **빈 값 맨 뒤(하단) 고정**: 날짜/수치가 빈 항목은 오름차순/내림차순 정렬 방향과 무관하게 항상 리스트의 맨 끝(하단)으로 보내도록 방어(`a.empty() ? 1 : (b.empty() ? -1 : compare)`).
  2. **동일 값 2차 정렬 키**: 날짜가 동일한 다수 항목 간의 위치 튐(화면 불안정)을 방지하기 위해 프로그램 명(`displayName`) 등 고유 키로 2차 정렬을 수행할 것.
  3. **헤더 정렬 화살표(HDF_SORTUP / HDF_SORTDOWN) 시각화**: `Header_GetItem` / `Header_SetItem`을 통해 현재 정렬 중인 컬럼과 방향(▲/▼)을 사용자에게 명확히 피드백할 것.

### 🪟 작업표시줄 클릭 및 창 활성화(`WM_ACTIVATE`) 시 스마트 데이터 자동 동기화 패턴
- **배경 및 UX 개선**: 사용자가 브라우저나 외부에서 프로그램을 설치/삭제한 후 작업표시줄 아이콘을 눌러 메인 창을 다시 활성화했을 때, 수동 새로고침(F5)을 누르지 않아도 최신 데이터가 반영되어 있어야 최상의 UX가 제공됨.
- **방지 원칙**:
  1. **활성화 감지**: `WM_ACTIVATE`에서 `LOWORD(wParam) != WA_INACTIVE && !HIWORD(wParam)`(활성화 및 비최소화)를 포착하여 갱신 트리거.
  2. **디바운싱/쿨다운**: 작업표시줄 클릭 연타나 빠른 창 전환 시 불필요한 디스크/레지스트리 중복 스캔을 방지하기 위해 최소 1초 이상의 쿨다운(`GetTickCount64() - lastTick >= 1000`)을 필수로 둘 것.
  3. **지연 탭 갱신(Lazy Refresh)**: 비활성 탭에 있을 때 창이 켜졌다면 즉시 무거운 새로고침을 돌리지 말고 플래그(`m_needRefreshOnTab = true`)를 둔 뒤, 사용자가 해당 탭으로 전환(`OnTabChanged`)할 때 필요한 순간에만 새로고침을 수행할 것.

---

# 2. 시스템 최적화 및 clearMax 프로젝트 특화 실수 방지 (Project-Specific Traps)

본 프로젝트(시스템 청소, 공간 분석, 시작프로그램, 레지스트리 관리, 파일 분쇄) 도메인 특성상 반드시 지켜야 하는 성능 및 안정성 규칙입니다.

### 🔍 데이터 수집 시 레지스트리 유연한 파싱 (Fallback 구현)
- Windows 레지스트리를 통해 프로그램 정보 등을 조회할 때, `InstallLocation` 같은 표준 키는 비어있거나 누락된 경우가 매우 많음.
- 항상 특정 키 값이 비어있을 것을 가정하고, `UninstallString`이나 `DisplayIcon` 같은 다른 문자열에서 `.exe` 경로와 디렉토리를 역추적해내는 **Fallback(예비) 로직**을 반드시 구현하여 데이터 수집의 정확도와 안정성을 높일 것.
- `InstallDate` 역시 `YYYYMMDD` 표준 외에 Qt(`Wed Jan 28 11:16:29 2026`), `YYYY-MM-DD`, `MM/DD/YYYY` 등 비표준 문자열이 섞일 수 있으므로, 수집 단계에서 반드시 `YYYYMMDD`로 정규화(실패 시 레지스트리 키 수정 시각 Fallback)하여 정렬 왜곡 및 표시 불일치를 방지할 것.

### 👤 다중 사용자 환경(Fast User Switching/로그아웃·로그인)에서의 시작프로그램 및 트레이 아이콘 처리
- **관리자 권한 시작프로그램 일원화 및 계정별 분리**: UAC 프롬프트 없이 최고 권한(`HIGHEST`)으로 실행하기 위해서는 레지스트리 `Run` 키 대신 작업 스케줄러(`schtasks`)를 사용해야 함. 여러 사용자가 사용하는 환경에서 작업명 충돌을 방지하기 위해 `TaskName_<UserName>`과 같이 계정별로 스케줄 작업을 분리하고, 레지스트리에 남아있는 기존 Run 키 값은 삭제(Clean-up)하여 작업 스케줄러 하나로 일원화할 것.
- **세션 격리와 단일 인스턴스 뮤텍스**: `Global\` 네임스페이스 뮤텍스를 사용할 경우 다른 사용자가 로그인했을 때 이미 프로세스가 실행 중인 것으로 오인하여 창이나 트레이 없이 조용히 종료됨. 사용자 세션별로 UI/트레이가 독립적으로 동작해야 한다면 세션 로컬 뮤텍스(`Local\`)를 사용하고, `WTSGetActiveConsoleSessionId()`와 `ProcessIdToSessionId()`를 비교하여 백그라운드 비활성 세션에서의 오작동을 차단할 것.
- **작업표시줄 재시작 감지(`TaskbarCreated`)**: 로그아웃/로그인 또는 Explorer 재시작 시 작업표시줄이 재생성되며 트레이 아이콘이 유실됨. 이를 방지하기 위해 `RegisterWindowMessage(L"TaskbarCreated")`를 등록하고 수신 시 트레이 아이콘을 재등록해야 함. 이때 트레이용 숨김 창을 `HWND_MESSAGE`(메시지 전용 창)로 생성하면 브로드캐스트 메시지를 수신할 수 없으므로, 반드시 일반 최상위 숨김 윈도우(`WS_POPUP`, Parent 없음)로 생성해야 함.

### 🧹 파일 점유(Sharing Violation) 처리 및 안전한 파일 분쇄/정리
- 실행 중인 프로세스가 점유하고 있는 파일이나 시스템 로그는 강제 삭제 시 실패하므로, 에러를 유연하게 핸들링하고 스캔/정리 배치가 중단되지 않도록 보호할 것.
- 파일 완전 분쇄(`FileShredder`) 시에는 파일 크기를 0으로 자르기 전에 난수/0x00 덮어쓰기 및 `FlushFileBuffers`를 거친 후 파일명을 무작위 문자열로 변경하여 디렉터리 엔트리 흔적까지 완전히 제거할 것.

### 🛡️ 중지 불가 서비스 및 자체보호(Self-Defense) 무력화: [SafeBoot Minimal 무인 시스템 서비스] 숙청
- **자체보호(Self-Defense) 드라이버의 한계와 안전모드의 절대적 필요성**: 백신, 은행 보안, DRM 등은 `Boot/System` 시작 유형(`Start=0/1`)의 커널 필터 드라이버가 부팅 극초기에 로드되어 파일을 선점하고 레지스트리 수정을 실시간 차단(`ObRegisterCallbacks`)함. 일반 부팅 환경에서는 지연 삭제(`MOVEFILE_DELAY_UNTIL_REBOOT`)조차 무력화될 수 있으므로, **타사 보안 커널 드라이버가 100% 꺼지는 유일한 환경인 '안전모드' 숙청 방식이 필수**임.
- **과거 RunOnce 방식의 치명적 한계 (로그인 대기 멈춤 & BCD 루프)**:
  - `RunOnce` 키는 사용자가 안전모드로 진입한 후 **계정 로그인을 완료하여 Explorer가 로드될 때까지 실행되지 않음**. 이로 인해 사용자가 로그인 창에서 멈춰있다가 재부팅하여 BCD 안전모드 루프에 갇히는 사고가 발생함.
- **해결: SafeBoot Minimal 무인 시스템 서비스 파이프라인**:
  1. `HKLM\SYSTEM\CurrentControlSet\Control\SafeBoot\Minimal\ClearMaxPurgeSvc` = `"Service"` 및 `Network` 화이트리스트 등록.
  2. 바이너리 등록: `CreateService`로 `clearMax.exe /safepurge_service`를 자동 시작(`SERVICE_AUTO_START`) 서비스로 등록.
  3. **로그인 불필요 (무인 실행)**: PC가 안전모드로 부팅되자마자 로그인 창이 뜨기도 전(Session 0), `SYSTEM` 최고 권한으로 서비스가 즉시 기상.
  4. **루프 원천 차단 1단계**: 서비스 실행 즉시 0.001초 만에 `bcdedit /deletevalue {current} safeboot`를 가장 먼저 호출하여 어떤 예외 상황에서도 다음 부팅은 100% 정상 부팅 보장.
  5. **무저항 완전 삭제 2단계**: 드라이버가 꺼진 상태에서 대상 폴더 파일 속성 해제(`attrib`) 및 강제 삭제(`RemoveDirectory`, `DeleteFile`, `rd /s /q`), 연관 서비스 레지스트리 영구 삭제.
  6. **자체 정리 및 복귀 3단계**: 임시 서비스 및 SafeBoot 화이트리스트 레지스트리 키를 자체 삭제하고, 0초 만에 `InitiateSystemShutdownEx`로 일반 모드로 즉시 재부팅. 사용자는 로그인 화면조차 볼 필요 없이 정상 화면으로 자동 복귀 완결.
  7. **2중 안전망**: 순수 영문 ASCII로 구성된 보조 `safepurge.cmd` 및 `RunOnce`를 병행 등록하여 0.001%의 서비스 실행 실패 상황까지 방어.

### 🚀 강제 삭제 시 시작프로그램(Run, 바로가기, 작업 스케줄러) 전수 연동 영구 제거
- 프로그램 강제 삭제(`forceRemoveProgram`) 시 바이너리 파일과 서비스만 지우면 레지스트리 `HKLM/HKCU Run`, 시작프로그램 폴더 바로가기(`.lnk`), 작업 스케줄러(`schtasks`)에 등록된 시작 항목이 유령(Orphan)으로 남아 부팅 오류나 백그라운드 찌꺼기를 유발함.
- 따라서 프로그램 경로 식별 즉시 `StartupMgr::removeStartupItemsForProgram`을 호출하여 3종 시작 항목을 동시 소멸시키고, 안전모드 숙청 서비스 및 UI 갱신 단계에서 `cleanInvalidStartupItems()`를 연쇄 실행하여 유령 시작 항목을 100% 박멸할 것.

### 🖼️ 응용프로그램 및 시작프로그램 아이콘 다단계 Fallback 추출 파이프라인
- **실제 문제**: 레지스트리 `DisplayIcon` 키는 전체 따옴표(`"path,0"`), 음수 리소스 ID, 환경변수(`%ProgramFiles%`) 등 형식이 매우 다양하며, 오픈소스 및 다수 프로그램들이 `DisplayIcon` 키를 아예 작성하지 않아 아이콘이 기본 아이콘으로 누락되는 문제가 발생함. 시작프로그램 또한 따옴표 없는 공백 경로, rundll32 인자, 대소문자 `.exe` 미매칭 등으로 파일 경로 파싱이 깨짐.
- **방지 및 해결 원칙**:
  1. **추출 엔진**: `PrivateExtractIconsW` (User32)를 1순위로 사용하여 16x16 네이티브 크기 및 양수/음수 리소스 ID를 안전 추출하고, `SHGetFileInfoW`와 `ExtractIconExW`를 보조 안전망으로 둘 것.
  2. **프로그램 4단계 스마트 Fallback**: `DisplayIcon` 정규화 파싱 ➡️ `installLocation` 폴더 내 메인 실행파일(`.exe`/`.ico`) 자동 탐색 ➡️ Windows 공용/사용자 시작 메뉴(`.lnk`) 바로가기 역추적 ➡️ `uninstallString` 내 실행파일 추출.
  3. **시작프로그램 ImageList 안전 관리**: ImageList 0번에 시스템 기본 실행 아이콘(`IDI_APPLICATION`)을 등록하고 실패 항목에도 기본 인덱스를 할당하여 리스트뷰 아이콘 밀림/누락 버그를 원천 방지할 것.

### 🗂️ 탐색기 셸 확장(우클릭 메뉴) 명령 처리 시 독립 경량 전용 창(Standalone Lightweight Tool) 우선 아키텍처
- **실제 실수**: 탐색기 우클릭 파쇄 시 무거운 메인 프로그램(7개 탭, 트레이, 백그라운드 스레드)을 통째로 띄우고 `WM_COPYDATA`로 자식 탭에 메시지를 던지는 방식을 취함. 이로 인해 창 캡션 불일치(`FindWindow("clearMax")` vs `"clearMax - 클리어맥스"`)로 인한 인스턴스 탐색 실패, 자식 탭 메시지 핸들러 누락, 트레이 상주 시 창 복원 누락 등이 연쇄 발생하여 사용자가 우클릭을 눌러도 조용히 프로세스가 종료(무반응)되는 치명적 버그를 유발함.
- **방지 및 해결 원칙**:
  1. **독립 경량 창 조기 디스패치(Early Dispatch)**: 탐색기 컨텍스트 메뉴(`/shred`, `/analyze` 등)로 호출되는 명령줄 인자는 메인 인스턴스 뮤텍스(`CreateMutex`) 및 트레이 초기화보다 앞선 극초기 단계에서 가로채어, **가벼운 독립 전용 대화상자(`ShowStandaloneShredDialog`)**를 즉각 팝업시키고 작업 완료 시 프로세스를 즉시 종료할 것.
  2. **상주 상태 무관 0.1초 반응성**: 메인 프로그램이 트레이에 켜져 있든, 완전히 꺼져 있든 100% 무관하게 즉시 0.1초 만에 전용 창이 뜨도록 보장하여 극상의 사용자 경험(UX)을 제공할 것.
  3. **창 탐색 Fallback 안전망**: 부득이하게 실행 중인 메인 윈도우를 탐색해야 할 때는 단순 하드코딩 문자열 외에 `FindWindowW(..., L"clearMax - 클리어맥스")`와 `FindWindowW(..., L"clearMax")`를 다단계로 교차 검증하고, 수신 시 `SW_RESTORE` 및 `ForceForeground`를 반드시 동반할 것.

### 📑 탐색기 다중 파일/폴더 선택 시 창 난립 방지 및 단일 창 집합(Multi-File Aggregation) 아키텍처
- **실제 실수**: 탐색기에서 파일/폴더 여러 개를 드래그 선택하고 우클릭 메뉴를 실행하면 Windows가 각 항목마다 독립된 프로세스를 동시 기동한다는 점을 간과함. 프로세스 간 창 중복 방지 없이 각 프로세스가 다이얼로그를 띄워, 파일 3개를 선택했을 때 화면에 창이 3개나 난립하는 심각한 UX 참사를 초래함.
- **방지 및 해결 원칙**:
  1. **파쇄 전용 단일 뮤텍스(`Local\ClearMax_StandaloneShredMutex`)**: 최초 실행된 프로세스(Leader)만 뮤텍스를 잡고 대화상자를 띄우며, 고유 윈도우 프로퍼티(`ClearMax_ShredDialog`)를 창에 등록할 것.
  2. **후속 프로세스의 경로 전달 후 즉시 종료**: 뒤이어 동시 실행된 후속 프로세스들은 뮤텍스 중복(`ERROR_ALREADY_EXISTS`)을 감지하면, 최대 3초간 재시도 루프로 Leader 창을 탐색하여 `WM_COPYDATA`로 자신이 맡은 파일/폴더 경로만 쏙 넘겨주고 즉시 프로세스를 조용히 종료(`return 0`)할 것.
  3. **다중 파일 목록 수용 UI (`ListBox`)**: 대화상자는 단일 텍스트가 아닌 `ListBox`와 카운트 라벨(`총 N개 항목`)을 탑재하여, 전달받은 경로들을 실시간으로 목록에 추가하고 한 번의 클릭으로 일괄 순차 파쇄를 수행할 것.
  4. **폴더 재귀 파쇄 지원**: `FileShredder::shredPath`가 일반 파일과 디렉터리를 자동 분기하여, 폴더 내부의 모든 하위 파일/하위 폴더를 재귀적으로 안전 덮어쓰기 파쇄 후 빈 디렉터리까지 완전 소멸시키므로 파일+폴더 혼합 선택도 안전하게 지원할 것.

### 📱 USB 외장 드라이브 및 스마트폰(MTP/WPD) 통합 열거 및 핫플러그(WM_DEVICECHANGE) 파이프라인
- **실제 문제**:
  - `GetLogicalDrives()`만 사용하면 휴대폰(안드로이드/아이폰 등 스마트폰)은 드라이브 문자(A~Z)가 할당되지 않는 WPD(Windows Portable Devices / MTP) 인터페이스를 사용하므로 목록에서 완전히 누락됨.
  - USB 외장 HDD/SSD는 `DRIVE_FIXED`로 반환되므로 단순 `GetDriveType`만으로는 USB인지 구분할 수 없으며, 단순히 `E:\`로만 표시되어 사용자가 USB인지 로컬 디스크인지 식별할 수 없음.
  - 프로그램이 켜진 상태에서 USB나 스마트폰을 꽂아도 드라이브 목록이 갱신되지 않아 재실행해야 하는 불편이 발생함.
- **방지 및 해결 원칙**:
  1. **WPD API (`IPortableDeviceManager`) 연동**: `CoCreateInstance(CLSID_PortableDeviceManager)`를 통해 연결된 스마트폰(Galaxy, iPhone 등)의 FriendlyName 및 장치 모델명을 수집하여 `[휴대폰] 희의 S23+ (SM-S916N, MTP)` 형태로 드라이브 목록에 명확히 표출할 것.
  2. **USB/SD 정밀 버스 감지 (`IOCTL_STORAGE_QUERY_PROPERTY`)**: 드라이브 핸들(`\\.\X:`)을 열어 `STORAGE_DEVICE_DESCRIPTOR::BusType`을 조회, `BusTypeUsb` 및 `BusTypeSd`를 감지하여 외장 하드와 USB 메모리를 100% 정밀 분류하고 볼륨명, 파일시스템, 총 용량을 함께 친절히 표시할 것.
  3. **실시간 핫플러그 감지 (`WM_DEVICECHANGE`)**: 메인 창 프로시저에서 `DBT_DEVICEARRIVAL`, `DBT_DEVICEREMOVECOMPLETE`, `DBT_DEVNODES_CHANGED` 수신 시 파쇄/복구/공간 분석 3대 탭의 드라이브 콤보박스를 즉시 동기화 새로고침할 것.
  4. **라벨 상세화에 따른 RC 컨트롤 너비 확장 및 드롭다운(`CB_SETDROPPEDWIDTH`) 필수**:
     - **실제 실수**: 드라이브 콤보박스에 상세 정보(`C:\ [로컬 디스크] (os, NTFS, 930.9 GB)`)나 스마트폰 장치명을 넣었음에도, `.rc` 파일의 콤보박스 너비(50~80 DLU)를 방치하여 닫힌 상태 및 드롭다운 목록에서 텍스트가 심하게 짤리는 엉성한 UI 참사를 유발함.
     - **방지 원칙**: `.rc` 다이얼로그의 콤보박스 너비를 최소 150~175 DLU 이상으로 대폭 확장하고, 초기화 시 `SendMessage(hCombo, CB_SETDROPPEDWIDTH, 450, 0)`를 호출하여 드롭다운 리스트가 열릴 때 450px 이상으로 시원하게 펼쳐져 1글자도 잘리지 않도록 보장할 것.
  5. **스마트폰(MTP) SpaceAnalyzer 실제 트리 구조 분석 및 유령 장치(Dangling Instance) 오매칭 방지**:
     - **실제 실수**: MTP 장치 스캔 시 Windows PnP에 등록된 동일 장치명(`희의 S23+`)의 인스턴스가 2개(0: 과거 유령 장치, 1: 실제 활성 장치) 존재할 때, 단순 이름 매칭으로 유령 장치(오브젝트 수 0개)를 선택하여 스캔이 0초 만에 빈 결과로 끝나버리는 치명적 버그 발생. 또한 UI 스레드 COM 초기화(`CoInitializeEx`) 누락으로 장치 열거 실패 위험 초래.
     - **방지 원칙**:
       1. `IsMtpDeviceActive(deviceId)`를 구현하여 `WPD_DEVICE_OBJECT_ID` 아래 실제 스토리지(`s10001` 등) 오브젝트가 존재하는지 열어보고 확인한 활성 디바이스만 1순위로 필터링 및 매칭할 것.
       2. `wWinMain` 시작 시 `CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)` 호출을 필수로 보장할 것.
       3. WPD API(`IPortableDevice`, `IPortableDeviceContent`, `IEnumPortableDeviceObjectIDs`, `IPortableDeviceProperties`)를 사용하면 스마트폰 내부 저장소의 모든 폴더/서브폴더/파일의 실제 바이트 크기(`WPD_OBJECT_SIZE`)와 이름(`WPD_OBJECT_NAME`)을 100% 읽어올 수 있음. `SpaceAnalyzer::scanMtpDevice` 재귀 엔진을 구축하여 스마트폰의 사진, 동영상, 음악, 문서 등 모든 내부 디렉터리를 `DirNode` 트리에 즉각 빌드하고, 일반 하드디스크와 동일하게 용량순/이름순 정렬 및 시각적 트리 탐색을 완벽 지원할 것.
       4. 스캔 시작 즉시 TreeView에 루트 노드를 바로 등록(`TreeView_InsertItem`)하여 사용자가 반응을 즉각 체감할 수 있도록 할 것.
  6. **복구(Recovery) 모듈 파일시스템 Fallback 완결성**: 스캔 단계뿐 아니라 실제 파일 복구 단계(`recoverFile`)에서도 `NtfsRecovery` 실패 시 `FatRecovery`를 연쇄 호출하여 FAT32/exFAT(대다수 USB 메모리 및 SD 카드) 복구가 정상 동작하도록 보장할 것.

### ⚡ 설치 프로그램 새로고침 시 극심한 딜레이 방지: 메모리 캐시 및 차분 갱신(Delta Update) 원칙
- **실제 실수**:
  - 설치 프로그램 탭에서 새로고침(`PopulateProgramsList`)을 누를 때마다 기존 데이터를 무조건 전량 파기(`ImageList_RemoveAll`)하고, 수백 개의 프로그램 아이콘을 4단계 Fallback(특히 시작 메뉴 전체를 매 프로그램마다 `fs::recursive_directory_iterator`로 전수 뒤짐)으로 처음부터 100% 다시 추출함.
  - 프로그램 200개 기준으로 매 새로고침마다 약 10만 회 이상의 디스크 I/O가 발생하여 UI가 수십 초간 멈추고 심각한 성능 저하를 초래함.
- **방지 및 해결 원칙**:
  1. **시작 메뉴 바로가기 전역 1회성 인덱싱 (`BuildStartMenuCache`)**:
     - 시작 메뉴(`CSIDL_COMMON_PROGRAMS`, `CSIDL_PROGRAMS`)의 `.lnk` 파일과 target 경로를 프로그램별로 매번 디스크 순회하지 말고, 메모리 벡터(`s_startMenuShortcuts`)에 1회만 캐싱하여 디스크 I/O를 0으로 단축할 것.
  2. **메모리 캐시 보존 및 차분 대조 (Delta Update)**:
     - 기존 `m_programs` 목록을 `std::unordered_map`으로 인덱싱(`registryKeyPath` 기준).
     - 레지스트리에서 새 목록을 읽어온 뒤, 기존에 이미 존재하는 프로그램(버전, 아이콘 경로, 설치 위치 등 미변경)은 기존 `iconIndex`, `lastUsedDate`, `isGhost`를 0.0001초 만에 그대로 재사용하고 아이콘 추출 및 디스크 조회를 100% Skip할 것.
  3. **이미지 리스트(`ImageList`) 무분별한 파기 금지**:
     - 새로고침 시 `ImageList_RemoveAll`을 호출하지 말고 기존에 로드된 아이콘들을 유지하며, 신규 설치되거나 아이콘이 변경된 프로그램만 `ImageList_AddIcon`으로 추가할 것.
  4. **백그라운드 디스크 I/O(최근 사용 날짜 등) 차분 선별 갱신**:
     - 이미 날짜가 조회된 프로그램은 백그라운드 스레드에서 재조회하지 말고, 신규/미확인 항목(`lastUsedDate.empty()`)만 선별하여 비동기 갱신할 것.
  5. **효과**: 새로고침 소요 시간이 수십 초에서 0.03초(즉각 완료)로 극대화됨.
  6. **CoInitializeEx(S_FALSE) 오판으로 인한 COM 카운트 파괴 참사 방지**:
     - **실제 실수**: `StartupMgr::resolveShortcutTarget` 및 스케줄러 등에서 `HRESULT hr = CoInitializeEx(...)` 호출 후 `bool coInit = SUCCEEDED(hr);`로 `CoUninitialize()` 호출 여부를 결정함. 메인 UI 스레드가 이미 COM을 초기화해 둔 상태에서는 `S_FALSE`가 반환되는데, `SUCCEEDED(S_FALSE)`는 `true`이므로 루프를 돌며 `CoUninitialize()`가 수백 번 호출되어 메인 스레드의 COM이 완전히 언로드됨. 이 상태에서 새로고침을 다시 하거나 셸 API 호출 시 즉각 프로세스 크래시(`0xC0000005`) 유발.
     - **방지 원칙**: 로컬 헬퍼 함수에서 COM을 초기화할 때는 **반드시 `bool coInit = (hr == S_OK);`로만 검사**하여, 해당 함수가 최초로 COM을 초기화한 경우에만 언로드하도록 엄격히 제한할 것 (`S_FALSE`는 부모 스레드가 소유하므로 절대 건드리지 말 것).
  7. **백그라운드 워커 스레드 컬렉션 공유 배제 및 완전 격리(독립 값 복사) 원칙**:
     - **실제 실수**: 메인 스레드의 `m_programs` 벡터를 백그라운드 날짜 조회 스레드가 `m_programs[i]` 형태로 직접 참조함. 새로고침이 0.03초 만에 즉시 끝나게 되자, 사용자가 새로고침을 다시 누르는 순간 메인 스레드가 `m_programs = std::move(newPrograms)`로 기존 버퍼를 해제해버렸고, 워커 스레드가 해제된 힙 메모리를 참조하여 `Access Violation` 크래시 발생.
     - **방지 원칙**: 백그라운드 스레드에는 컨테이너의 포인터나 인덱스 대신, 비동기 작업에 필요한 데이터만 독립 구조체(`DateFetchTask`)로 **값 복사(Deep Copy/std::move)**하여 스레드에 넘길 것. 워커 스레드는 메인 컨테이너에 일절 접근하지 않으며, 결과는 `epoch`와 함께 윈도우 메시지(`PostMessageW`)로 메인 스레드에 안전하게 반환받아 메인 스레드에서만 갱신할 것.
  8. **RegQueryValueExW 문자열 버퍼 할당 시 힙 오버런(Heap Corruption 0xc0000374) 방지**:
     - **실제 실수**: `RegQueryValueExW`로 크기를 조회한 후 `std::vector<wchar_t> buffer(bufferSize / sizeof(wchar_t))`로 정확히 나눈 크기만 할당함. 일부 손상된 레지스트리 키의 바이트 수가 홀수이거나 null-terminator가 누락된 경우, 두 번째 호출에서 할당된 힙 버퍼 크기를 1~2바이트 초과하여 기록(Heap Overrun)하면서 NT Heap 청크 메타데이터를 파괴함. 결과적으로 다음 메모리 해제나 재할당 시점에 `0xc0000374 (STATUS_HEAP_CORRUPTION)`로 프로세스가 강제 종료됨.
     - **방지 원칙**: 레지스트리 문자열 버퍼 할당 시에는 **반드시 `(bufferSize / sizeof(wchar_t)) + 2` 이상의 넉넉한 여유 버퍼를 0으로 초기화**하여 할당하고, `bufferSize > 0` 검증을 필수로 둘 것.
  9. **새로고침 시 재진입 가드(Re-entrancy Guard) 및 Epoch 진입 즉시 갱신**:
     - **실제 실수**: 새로고침 버튼 핸들러에서 검색창을 비우기 위해 `SetDlgItemTextW(..., L"")`를 호출하자마자 `EN_CHANGE` 이벤트가 동기적으로 트리거되어 `FilterProgramsList`가 실행되고, 직후 `PopulateProgramsList`가 또 `FilterProgramsList`를 호출하면서 리스트뷰 삭제/재배치가 중첩 충돌함. 또한 `++m_dateFetchEpoch`를 작업 맨 끝에서 올리는 바람에 이전 스레드가 즉시 멈추지 않고 계속 데이터를 쏘아대는 레이스 컨디션 발생.
     - **방지 원칙**: 새로고침 진입 즉시 `m_bUpdatingPrograms = true` 가드를 걸어 중복 필터링을 방어하고, 함수 첫 줄에서 `int epoch = ++m_dateFetchEpoch;`를 최우선으로 실행하여 이전 백그라운드 스레드를 0.0001초 만에 즉각 탈출시킬 것.
  10. **시작 프로그램 목록(StartupMgr) 아이콘 캐싱 및 상태 보존 원칙**:
     - **배경**: 시작 프로그램 탭에서도 새로고침(`PopulateStartupList`) 시 `ImageList_RemoveAll`을 호출하고 매번 디스크의 `.exe` 바이너리에서 아이콘을 재추출하던 구조적 비효율 존재.
     - **해결 원칙**:
       1. `m_startupCache` (키: `location|name|command`) 영구 해시맵을 구축하여 기존 로드된 `iconIndex`를 0.0001초 만에 재사용하고 디스크 I/O를 100% Skip할 것.
       2. `ImageList_RemoveAll`을 배제하고 신규 등록된 시작 프로그램만 `m_hStartupImageList`에 추가할 것.
       3. `FilterStartupList`에 `WM_SETREDRAW` 가드와 선택 항목/스크롤 위치(`topIndex`) 복원 파이프라인을 적용하여 화면 깜빡임과 포커스 이탈을 원천 방지할 것.
  11. **리스트뷰 새로고침 시 깜빡임(Flicker) 완전 박멸 원칙 (더블 버퍼링 & 배경 소거 금지)**:
     - **실제 실수**: 프로그램 관리 탭에는 `LVS_EX_DOUBLEBUFFER`가 걸려있어 부드럽게 갱신되었으나, 시작 프로그램 탭 리스트뷰(`IDC_LIST_STARTUP`)에는 더블 버퍼링 스타일이 누락되어 있고 `InvalidateRect(..., TRUE)`로 배경을 흰색으로 강제 소거하면서 새로고침 시 화면이 번쩍거리는 플래시(깜빡임) 발생.
     - **방지 원칙**:
       1. 모든 Win32 리스트뷰(`SysListView32`) 초기화 시에는 **`LVS_EX_DOUBLEBUFFER` 확장 스타일을 무조건 기본 적용**할 것.
       2. 리스트뷰 갱신 후 화면 무효화 시 **`InvalidateRect(hList, NULL, FALSE)` (bErase=FALSE)**를 지정하여 배경 재소거로 인한 깜빡임을 원천 차단할 것.
  12. **EasyInstall 인스톨러 연동 시 --register 무음(Silent) 등록 지원 필수 (설치 중 창 팝업 방지)**:
     - **실제 실수**: `EasyInstall` 빌더는 설치 막바지에 셸 확장 및 환경 등록을 위해 `mainExe --register`를 백그라운드로 자동 실행함. 그러나 대상 프로그램(`clearMax.exe`)에서 `--register` 명령줄 옵션을 처리하지 않아, 설치가 끝나기도 전에 메인 윈도우와 트레이가 먼저 화면에 팝업되어 버림. 또한 5초간 프로세스 종료를 대기하다 타임아웃 후에야 "설치 완료" 페이지가 뜨는 치명적인 UX 참사 발생.
     - **방지 원칙**: 모든 Win32 프로그램의 진입부(`wWinMain`)에서는 반드시 **`--register` 및 `--unregister` 인자를 감지**하여, 셸 컨텍스트 메뉴 등록이나 환경설정만 조용히 완료한 후 **창을 일절 띄우지 않고 즉시 0초 만에 `return 0`으로 종료**하도록 무음 등록 파이프라인을 100% 필수 구현할 것.

---

# 3. 프로젝트 핵심 모듈 및 아키텍처 (Core Architecture)

시행착오를 거쳐 검증된 본 프로젝트만의 핵심 모듈 구조입니다.

### 1. SpaceAnalyzer (디스크 공간 트리 및 크기 집계)
- 백그라운드 스레드에서 비동기 디렉터리 순회를 수행하여 UI 프리징 방지.
- 대규모 디렉터리 확장 시 스크롤 위치 보존 및 `SysTreeView32` 가상화 탐색.

### 2. SystemCleaner (안전한 정크 파일 정리 엔진)
- 브라우저 캐시, Windows 임시 폴더, 시스템 로그, 덤프 파일 대상별 모듈화.
- 점유 중인 파일 안전 스킵 및 전체 용량 계산/삭제 결과 집계.

### 3. StartupMgr (시작프로그램 통합 제어)
- 작업 스케줄러(`schtasks`)와 레지스트리(`HKCU/HKLM Run`) 항목을 단일 UI에서 파싱 및 제어.
- 관리자 권한 상승 스케줄 작업과 계정별 작업 격리 지원.

### 4. FileShredder (DoD 5220.22-M 영구 삭제 엔진)
- 다단계 덮어쓰기(0x00, 0xFF, 난수) + 메타데이터 무작위 치환 + 파일 삭제 파이프라인.

### 5. RegistryMgr (무효 레지스트리 및 흔적 정리)
- 잘못된 경로 참조 키, 미사용 확장자 연결, MRU 히스토리 안전 분석 및 정리.
- **MSI 삭제 명령 정규화 (v1.26)**: MSI로 설치된 프로그램은 `UninstallString`이 삭제(`MsiExec.exe /X{GUID}`)가 아니라 설치/수정(`MsiExec.exe /I{GUID}`)으로 등록되는 경우가 대부분이다. 윈도우 "앱 삭제"는 이를 `/X`로 바꿔 실행하지만, `UninstallString`을 그대로 `CreateProcess`로 실행하면 수정/복구만 되고 삭제되지 않는다 (실제 사례: Google Earth Pro, 2026-12-16 사용자 보고). 삭제 실행 전 `normalizeUninstallCommand`로 msiexec의 `/I{GUID}`를 `/X{GUID}`로 변환하고, `REG_EXPAND_SZ` 환경변수도 함께 확장할 것 (`CreateProcess`는 환경변수를 확장하지 않음).
- **스토어(MSIX) 앱 목록 표시 (v1.27)**: 마이크로소프트 스토어 앱은 `Uninstall` 레지스트리에 등록되지 않아 레지스트리 스캔만으로는 목록에 안 뜬다 (2026-12-23 사용자 보고). `PackageManager.FindPackagesForUser`로 패키지를 따로 스캔해 합치고(프레임워크/리소스/System 서명 제외, 표시 이름 없는 것 제외, 이름 중복 시 레지스트리 쪽 유지), 삭제는 `RemovePackageAsync`로 한다. 스토어 앱은 삭제 창 없이 바로 지워지므로 UI에서 먼저 확인을 받고, 강제 삭제(폴더 직접 삭제)는 패키지 등록이 깨지므로 금지한다.
- **모달 확인 창 뒤 항목 참조 무효화 (v1.28)**: 프로그램 목록 항목을 `const ProgramInfo&` 참조로 잡은 채 MessageBox를 띄우면, 창이 닫힐 때 WM_ACTIVATE 자동 새로고침이 `m_programs`를 교체해 참조가 무효가 된다. 그 상태로 읽으면 크래시하거나 엉뚱한 패키지를 지우려 한다 (2026-12-23 다른 PC에서 스토어 앱 삭제 시 크래시 보고). 삭제/강제삭제/폴더열기 분기에서는 항목을 값으로 복사해 쓸 것.
- **유령 항목 삭제 (v1.29)**: 설치 폴더·삭제 프로그램이 사라지고 레지스트리만 남은 항목(Grim Dawn 사례, 2026-12-23 사용자 보고)은 일반 제거를 눌러도 실행할 파일이 없어 아무 일도 안 일어났다. 삭제 프로그램 파일이 없으면(`isUninstallerMissing`, msiexec/rundll32 제외) 목록에서 항목만 제거할지 묻고 레지스트리 키를 지운다(`removeGhostEntry`). 삭제 프로그램 실행 자체가 실패한 경우도 같은 선택지를 준다.
- **시작프로그램 자동 정리 위치 이동 (v1.30)**: "정리" 탭의 "시작프로그램 (파일 없음)" 체크박스를 없애고, "시작 프로그램" 탭을 열 때 `cleanInvalidStartupItems()`가 자동으로 돌게 했다 (2026-12-23 사용자 지시). 정리된 개수가 있을 때만 알림을 띄운다.
- **공간 분석 중지 + 전용 우클릭 메뉴 (v1.31)**: 스캔 취소 인프라(`m_cancelAnalyzer`)는 있었지만 UI가 없어 스캔 버튼이 진행 중 "중지"로 바뀌게 했다. 우클릭이 탐색기 셸 메뉴(`ShowExplorerContextMenu`, QueryContextMenu가 셸 확장 전부 로딩)라 스캔 중 디스크가 바쁠 때 심하게 버벅였음 — 공간 분석에서는 폴더 열기/삭제(휴지통) 2개짜리 전용 메뉴로 교체 (2026-12-23 사용자 지시). 스캔 중 삭제 시 스캔 스레드가 노드를 참조할 수 있어 `removeNode`로 노드를 해제하지 않고 트리 항목만 제거한다.
- **시작프로그램 정리 버튼 (v1.32)**: v1.30의 탭 열 때 자동 정리가 탭 전환을 버벅이게 해서 제거하고, 시작 프로그램 탭에 "파일 없는 항목 정리" 버튼을 추가했다 (2026-12-23 사용자 지시). 정리는 백그라운드 스레드에서 돌고 완료 시 목록 새로고침 + 개수 알림.

## 공통 규칙: 설치 완료 전 프로그램 실행 금지 (2026-12-31 사용자 지시)
- 설치 프로그램(Setup)은 설치가 완전히 끝난 뒤에만 프로그램을 실행한다. 파일 복사·바로가기·시작프로그램 등록·제거 정보 등록이 끝나기 전에 프로그램 창(설정 창 포함)이 뜨면 안 된다.
- 실행은 설치 완료 화면의 "프로그램 실행" 체크박스(기본 체크)를 켠 상태로 완료 버튼을 눌렀을 때만 한다.
- 업데이트 설치 경로도 같다: 설치가 완전히 끝난 뒤에만 프로그램을 재실행한다.
- 단일 인스턴스 앱은 설치 중 실행되면 설정 창을 띄울 수 있으므로, 설치 중 앱을 실행해 검증/등록하는 방식은 금지한다. 검증은 --selftest 같은 창 없는 모드로 한다.
- 이 규칙은 모든 프로그램 공통이다. (EasyCapture v1.0.0에서 설치 완료 전에 프로그램 창이 먼저 떠서 사용자가 지적함 — 반복되는 문제라 공통사항으로 기록)
- **easyinstall의 `--register`/`--unregister` 자동 호출은 기본 꺼짐(opt-in)이다 (2026-12-31 사용자 결정, easyinstall v1.0.12).** 파일 연결·셸 메뉴 등록이 필요한 프로그램만 패키징 시 `package_dist.ps1 -Register`(또는 easyinstall CLI `--register 1`, GUI 체크박스)로 켠다. opt-in 현황: clearMax·easypic·easyzip(파일 연결/셸 메뉴), easycapture(시작프로그램 경로 갱신/해제), easyplayer(--unregister 파일 연결 정리). 나머지는 호출하지 않는다. 그래도 프로그램 진입부에서 `--register`/`--unregister`를 창 없이 처리하는 무음 처리는 방어선으로 유지한다.

## tailremote 패널 스타일 디자인 (2027-01-01, v1.35)
- UI는 흰색 배경(#FFFFFF, 회색 배경 금지), 둥근 모서리 카드(테두리 #DDE1E8·그림자), 넉넉한 여백, 파란 주요 버튼(그라데이션 #2D75F0→#3A82F6), Segoe UI를 쓴다. 본문 #181B21, 보조 #707681, accent #347CF3. 연보라(라이트 퍼플)는 프로그램 UI 금지.
- 테마 구현은 `src/Theme.cpp`(`ClearMaxTheme::Apply`/`HandleMessage`) 한곳에서 한다. 탭은 알약형 오너드로우+탭 컨트롤 자체 페인트(고전 프레임 선 제거), 그룹박스는 카드, 버튼은 오너드로우(주요/보조/위험), 리스트 헤더는 커스텀 페인트.
- **입력 텍스트 박스 둥근 모서리 잘림 방지**: `EDITTEXT` 매크로는 `WS_BORDER`를 자동 추가하므로 Apply에서 `WS_BORDER`/`WS_EX_CLIENTEDGE`를 제거하고, 테두리는 안티앨리어싱+0.5px 안쪽 정렬로 컨트롤 위에 다시 그리며 모서리 바깥은 흰색으로 지운다. `WM_NCPAINT`도 막아 사각 테두리가 되살아나지 않게 한다(진행바도 동일). 캡처 확대(6배)로 모서리 잘림이 없는지 확인할 것.

### 🎨 디자인 수정 시 기존 렌더링 보호(더블 버퍼링) 해제 금지 (2027-01-01 v1.35 실수)
- **실제 실수**: clearMax는 과거 잔상/깜빡임 문제로 리스트뷰 `LVS_EX_DOUBLEBUFFER`, 트리뷰 `TVS_EX_DOUBLEBUFFER`, `WM_SETREDRAW` 가드, `InvalidateRect(..., FALSE)`를 적용해 둔 프로그램인데, v1.35 tailremote 스타일 디자인 수정에서 테마 오버레이가 이 보호를 우회했다. 리스트 둥근 테두리를 스크롤 영역 안에 그려 스크롤 비트블릿이 테두리 선을 끌고 올라가 잔상이 남았고, 탭 스트립이 페이지 영역까지 흰색으로 지우고(클리핑 없음), 다이얼로그/그룹박스/헤더가 배경 지우기 후 직접 그려 화면이 계속 깜빡였다. 사용자 지적: "이미 과거에 문제가 있어서 더블버퍼링 했던건데 왜 다 풀린거야".
- **방지 원칙**:
  1. 디자인/테마 수정을 하기 전에 기존 렌더링 보호 장치(더블 버퍼링, 부분 무효화, 배경 소거 금지, 클리핑)가 왜 있는지 git 히스토리와 본 문서에서 먼저 확인할 것. 보호를 제거·우회하는 그리기 코드를 추가하지 말 것.
  2. 커스텀 페인트(오너드로우, 탭, 헤더, 그룹박스, 진행바, 다이얼로그)는 메모리 DC에 완성한 뒤 무효 영역만 한 번 복사하는 더블 버퍼링이 기본이다. `WM_ERASEBKGND`에서 지우지 않고, `InvalidateRect(..., TRUE)`를 쓰지 않으며, 변경 영역만 무효화한다.
  3. 스크롤되는 컨트롤(리스트/트리/리스트박스)의 스크롤 영역 안에는 테두리·장식을 그리지 말 것. 둥근 모서리는 창 영역(`SetWindowRgn`)으로 클리핑하고 테두리는 부모가 바깥에서 그린다.
  4. 부모/탭 컨트롤은 `WS_CLIPCHILDREN`, 형제 컨트롤은 `WS_CLIPSIBLINGS`로 클리핑해 아래 컨트롤을 지우지 않게 한다.
  5. 디자인 수정 후에는 스크롤·리사이즈·연속 갱신에서 잔상/깜빡임이 없는지 캡처/수치로 검증하고 보고할 것. 정적 캡처 한 장으로 완료 보고 금지.

### 🔤 텍스트 입력 박스 세로 가운데 정렬 (2027-01-01 v1.37 실수)
- **실제 실수**: v1.35 디자인 수정에서 검색창에 플레이스홀더를 넣고 박스 높이는 그대로 뒀는데, 단일행 EDIT는 글자를 위쪽에 붙여 그려(EM_SETRECT top 무시) 검색 텍스트가 박스 위로 올라가 보였다. 사용자 지적: "검색 텍스트가 텍스트 바에서 위로 올라가있네.. 자꾸 이런 이유가 뭐지?", "기존엔 문제없었는데 왜 문제가 생기냐".
- **방지 원칙**:
  1. 텍스트 입력 칸은 `ES_MULTILINE` + `EM_SETRECT` top=(박스 높이-폰트 줄 높이)/2 로 글자 중심을 박스 중심에 맞추고, `WM_SIZE`/`WM_SETFONT`에서 다시 계산한다. Enter 줄바꿈과 붙여넣기 CR/LF는 차단해 단일행 동작을 유지한다.
  2. 플레이스홀더는 멀티라인 EDIT에서 큐 배너가 뜨지 않으므로 같은 중심선에 직접 그린다.
  3. 디자인 수정 전에는 기존 정상 동작(입력 정렬·스크롤 잔상/깜빡임·클릭 영역·탭 전환·리스트 선택/정렬·리사이즈·기본 버튼 Enter·키보드 포커스 표시)을 목록화하고, 수정 후 같은 항목을 전수 대조 검증한다. 오너드로우로 바꾸면 `BS_DEFPUSHBUTTON` 기본 버튼과 `TCS_FOCUSNEVER` 포커스 표시처럼 조용히 사라지는 동작이 있는지 확인할 것.
  4. 검증은 사용자 세션 실제 캡처의 픽셀 수치로 한다. SSH 세션 0 캡처는 검게 나와 무효다.

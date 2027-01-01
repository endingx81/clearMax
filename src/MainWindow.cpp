#include "MainWindow.h"
#include "Theme.h"
#include "FileShredder.h"
#include "BrowserCleaner.h"
#include "NtfsRecovery.h"
#include "FatRecovery.h"
#include "RegistryMgr.h"
#include "SystemCleaner.h"
#include "StartupMgr.h"
#include "../../common/AiOpenUpdater.h"
#include <windowsx.h>
#include <shobjidl.h>
#include <thread>
#include <shlobj.h>
#include <algorithm>
#include <chrono>
#include <shellapi.h>
#include <filesystem>
#include <sstream>
#include <shlwapi.h>
#include <winioctl.h>
#include <dbt.h>
#include <PortableDeviceApi.h>
#include <PortableDevice.h>
#pragma comment(lib, "shlwapi.lib")

namespace fs = std::filesystem;

static void ShowExplorerContextMenu(HWND hWnd, const std::wstring& path, POINT pt) {
    ITEMIDLIST* pidl = nullptr;
    HRESULT hr = SHParseDisplayName(path.c_str(), nullptr, &pidl, 0, nullptr);
    if (SUCCEEDED(hr)) {
        IShellFolder* pDesktop = nullptr;
        hr = SHGetDesktopFolder(&pDesktop);
        if (SUCCEEDED(hr)) {
            IShellFolder* pParent = nullptr;
            LPCITEMIDLIST pidlChild = nullptr;
            hr = SHBindToParent(pidl, IID_IShellFolder, (void**)&pParent, &pidlChild);
            if (SUCCEEDED(hr)) {
                IContextMenu* pContextMenu = nullptr;
                hr = pParent->GetUIObjectOf(hWnd, 1, &pidlChild, IID_IContextMenu, nullptr, (void**)&pContextMenu);
                if (SUCCEEDED(hr)) {
                    HMENU hMenu = CreatePopupMenu();
                    if (hMenu) {
                        hr = pContextMenu->QueryContextMenu(hMenu, 0, 1, 0x7FFF, CMF_NORMAL);
                        if (SUCCEEDED(hr)) {
                            int command = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN, pt.x, pt.y, 0, hWnd, nullptr);
                            if (command > 0) {
                                CMINVOKECOMMANDINFO ci = {0};
                                ci.cbSize = sizeof(CMINVOKECOMMANDINFO);
                                ci.hwnd = hWnd;
                                ci.lpVerb = MAKEINTRESOURCEA(command - 1);
                                ci.nShow = SW_SHOWNORMAL;
                                pContextMenu->InvokeCommand(&ci);
                            }
                        }
                        DestroyMenu(hMenu);
                    }
                    pContextMenu->Release();
                }
                pParent->Release();
            }
            pDesktop->Release();
        }
        CoTaskMemFree(pidl);
    }
}

namespace {
    bool RunCommandHidden(const std::wstring& cmd, DWORD& exitCode) {
        STARTUPINFOW si = { sizeof(si) };
        PROCESS_INFORMATION pi = { 0 };
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;

        std::wstring cmdMutable = cmd;
        if (CreateProcessW(NULL, &cmdMutable[0], NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, INFINITE);
            GetExitCodeProcess(pi.hProcess, &exitCode);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            return true;
        }
        return false;
    }

    std::wstring GetAutoStartTaskName() {
        wchar_t szUserName[256] = { 0 };
        DWORD dwSize = 256;
        if (GetUserNameW(szUserName, &dwSize) && szUserName[0] != L'\0') {
            return L"clearMax_AutoStart_" + std::wstring(szUserName);
        }
        return L"clearMax_AutoStart";
    }

    void CleanLegacyAutoStart() {
        // 1. 레지스트리 Run 키에 남은 clearMax 값 정리 (작업 스케줄러로 일원화)
        HKEY hKey = NULL;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
            RegDeleteValueW(hKey, L"clearMax");
            RegDeleteValueW(hKey, L"ClearMax");
            RegCloseKey(hKey);
        }

        // 2. 레거시 단일 작업 스케줄(clearMax_AutoStart) 정리
        std::wstring curTask = GetAutoStartTaskName();
        if (curTask != L"clearMax_AutoStart") {
            DWORD exitCode = 0;
            RunCommandHidden(L"schtasks /Delete /TN \"clearMax_AutoStart\" /F", exitCode);
        }
    }
}

MainWindow::MainWindow(HINSTANCE hInstance) 
    : m_hInstance(hInstance), m_hWnd(NULL), m_hTabControl(NULL),
      m_hTabPrograms(NULL), m_hTabShredder(NULL), m_hTabBrowser(NULL), m_hTabRecovery(NULL), m_hTabSettings(NULL) {
    m_hProgImageList = ImageList_Create(16, 16, ILC_COLOR32 | ILC_MASK, 0, 100);
    m_hStartupImageList = ImageList_Create(16, 16, ILC_COLOR32 | ILC_MASK, 0, 100);
    m_currentDirNode = nullptr;
    m_cancelAnalyzer = false;
}

MainWindow::~MainWindow() {
    if (m_hProgImageList) ImageList_Destroy(m_hProgImageList);
    if (m_hStartupImageList) ImageList_Destroy(m_hStartupImageList);
}

bool MainWindow::Initialize() {
    CleanLegacyAutoStart();
    m_hWnd = CreateDialogParamW(m_hInstance, MAKEINTRESOURCEW(IDD_MAIN_DIALOG), NULL, MainDlgProc, (LPARAM)this);
    if (!m_hWnd) return false;
    return true;
}

static void ForceForeground(HWND hWnd) {
    if (!hWnd) return;
    HWND hCurWnd = ::GetForegroundWindow();
    DWORD dwMyID = ::GetCurrentThreadId();
    DWORD dwCurID = hCurWnd ? ::GetWindowThreadProcessId(hCurWnd, NULL) : 0;
    
    if (dwCurID != 0 && dwCurID != dwMyID) {
        ::AttachThreadInput(dwCurID, dwMyID, TRUE);
        ::SetWindowPos(hWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        ::SetWindowPos(hWnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        ::SetForegroundWindow(hWnd);
        ::BringWindowToTop(hWnd);
        ::AttachThreadInput(dwCurID, dwMyID, FALSE);
    } else {
        ::SetWindowPos(hWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        ::SetWindowPos(hWnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        ::SetForegroundWindow(hWnd);
        ::BringWindowToTop(hWnd);
    }
}

void MainWindow::Show() {
    if (m_hWnd) {
        if (!m_pendingShredPath.empty()) {
            std::wstring* pPath = new std::wstring(m_pendingShredPath);
            m_pendingShredPath.clear();
            TabCtrl_SetCurSel(m_hTabControl, 1);
            OnTabChanged();
            PostMessageW(m_hTabShredder, WM_APP_SHRED_PATH, 0, (LPARAM)pPath);
        } else if (!m_pendingAnalyzePath.empty()) {
            std::wstring* pPath = new std::wstring(m_pendingAnalyzePath);
            m_pendingAnalyzePath.clear();
            TabCtrl_SetCurSel(m_hTabControl, 5);
            OnTabChanged();
            PostMessageW(m_hTabAnalyzer, WM_APP_ANALYZE_PATH, 0, (LPARAM)pPath);
        }

        ShowWindow(m_hWnd, SW_RESTORE);
        ForceForeground(m_hWnd);
        UpdateWindow(m_hWnd);
    }
}

INT_PTR CALLBACK MainWindow::MainDlgProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    MainWindow* pThis = nullptr;
    if (message == WM_INITDIALOG) {
        pThis = (MainWindow*)lParam;
        SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)pThis);
        pThis->m_hWnd = hWnd;
    } else {
        pThis = (MainWindow*)GetWindowLongPtr(hWnd, GWLP_USERDATA);
    }

    if (pThis) {
        return pThis->HandleMainMessage(hWnd, message, wParam, lParam);
    }
    return FALSE;
}

INT_PTR MainWindow::HandleMainMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    { INT_PTR themeResult = 0; if (ClearMaxTheme::HandleMessage(hWnd, message, wParam, lParam, themeResult)) return themeResult; }
    switch (message) {
        case WM_GETMINMAXINFO: {
            LPMINMAXINFO lpMMI = (LPMINMAXINFO)lParam;
            lpMMI->ptMinTrackSize.x = 420;
            lpMMI->ptMinTrackSize.y = 350;
            return 0;
        }
        case WM_ACTIVATE: {
            WORD state = LOWORD(wParam);
            BOOL minimized = (BOOL)HIWORD(wParam);
            if (state != WA_INACTIVE && !minimized) {
                ULONGLONG now = GetTickCount64();
                if (m_hTabControl && m_hTabPrograms) {
                    int curSel = TabCtrl_GetCurSel(m_hTabControl);
                    if (curSel == 0) {
                        if (now - m_lastProgRefreshTick >= 1000) {
                            m_lastProgRefreshTick = now;
                            HWND hList = GetDlgItem(m_hTabPrograms, IDC_LIST_PROGRAMS);
                            if (hList) {
                                PopulateProgramsList(hList);
                            }
                        }
                    } else {
                        m_needProgRefreshOnTab = true;
                    }
                }
            }
            return (INT_PTR)TRUE;
        }
        case WM_SIZE: {
            if (wParam != SIZE_MINIMIZED && m_hTabControl) {
                RECT rcClient;
                GetClientRect(hWnd, &rcClient);
                SetWindowPos(m_hTabControl, NULL, 12, 10, rcClient.right - 24, rcClient.bottom - 20, SWP_NOZORDER);
                ResizeTabs();
            }
            return (INT_PTR)TRUE;
        }
        case WM_INITDIALOG:
            // Set the window icon (for Taskbar and Alt+Tab)
            SendMessageW(hWnd, WM_SETICON, ICON_BIG, (LPARAM)LoadIconW(GetModuleHandle(NULL), MAKEINTRESOURCEW(IDI_APP_ICON)));
            SendMessageW(hWnd, WM_SETICON, ICON_SMALL, (LPARAM)LoadIconW(GetModuleHandle(NULL), MAKEINTRESOURCEW(IDI_APP_ICON)));
            InitTabs();
            return (INT_PTR)TRUE;
            
        case WM_NOTIFY: {
            LPNMHDR lpnmhdr = (LPNMHDR)lParam;
            if (lpnmhdr->code == TCN_SELCHANGE && lpnmhdr->idFrom == IDC_TAB_MAIN) {
                OnTabChanged();
            }
            break;
        }

        case WM_DEVICECHANGE: {
            if (wParam == DBT_DEVICEARRIVAL || wParam == DBT_DEVICEREMOVECOMPLETE || wParam == DBT_DEVNODES_CHANGED) {
                RefreshAllDriveCombos();
            }
            break;
        }

        case WM_SYSCOMMAND:
            if ((wParam & 0xFFF0) == SC_MINIMIZE) {
                ShowWindow(hWnd, SW_HIDE);
                return (INT_PTR)TRUE;
            } else if ((wParam & 0xFFF0) == SC_CLOSE) {
                ShowWindow(hWnd, SW_HIDE);
                return (INT_PTR)TRUE; // Just hide, don't close. Tray icon handles exit.
            }
            break;
            
        case WM_COPYDATA: {
            PCOPYDATASTRUCT pcds = (PCOPYDATASTRUCT)lParam;
            if (pcds->dwData == 1) {
                std::wstring* pPath = new std::wstring((const wchar_t*)pcds->lpData);
                m_pendingShredPath = *pPath;
                TabCtrl_SetCurSel(m_hTabControl, 1); // Switch to shredder tab
                OnTabChanged();
                PostMessageW(m_hTabShredder, WM_APP_SHRED_PATH, 0, (LPARAM)pPath);
                return (INT_PTR)TRUE;
            } else if (pcds->dwData == 2) {
                std::wstring* pPath = new std::wstring((const wchar_t*)pcds->lpData);
                m_pendingAnalyzePath = *pPath;
                TabCtrl_SetCurSel(m_hTabControl, 5); // Switch to analyzer tab
                OnTabChanged();
                ShowWindow(hWnd, SW_RESTORE);
                ForceForeground(hWnd);
                PostMessageW(m_hTabAnalyzer, WM_APP_ANALYZE_PATH, 0, (LPARAM)pPath);
                return (INT_PTR)TRUE;
            }
            break;
        }

        case WM_CLOSE:
            ShowWindow(hWnd, SW_HIDE);
            return (INT_PTR)TRUE;

        case WM_DESTROY:
            PostQuitMessage(0);
            return (INT_PTR)TRUE;
    }
    return (INT_PTR)FALSE;
}

void MainWindow::InitTabs() {
    m_hTabControl = GetDlgItem(m_hWnd, IDC_TAB_MAIN);

    TCITEMW tie;
    tie.mask = TCIF_TEXT | TCIF_IMAGE;
    tie.iImage = -1;
    
    tie.pszText = (LPWSTR)L"프로그램 관리";
    TabCtrl_InsertItem(m_hTabControl, 0, &tie);
    
    tie.pszText = (LPWSTR)L"파일 파쇄기";
    TabCtrl_InsertItem(m_hTabControl, 1, &tie);
    
    tie.pszText = (LPWSTR)L"정리";
    TabCtrl_InsertItem(m_hTabControl, 2, &tie);
    
    tie.pszText = (LPWSTR)L"파일 복구";
    TabCtrl_InsertItem(m_hTabControl, 3, &tie);

    tie.pszText = (LPWSTR)L"시작 프로그램";
    TabCtrl_InsertItem(m_hTabControl, 4, &tie);

    tie.pszText = (LPWSTR)L"공간 분석";
    TabCtrl_InsertItem(m_hTabControl, 5, &tie);

    tie.pszText = (LPWSTR)L"환경 설정";
    TabCtrl_InsertItem(m_hTabControl, 6, &tie);

    m_hTabPrograms = CreateDialogParamW(m_hInstance, MAKEINTRESOURCEW(IDD_TAB_PROGRAMS), m_hTabControl, ProgramsDlgProc, (LPARAM)this);
    m_hTabShredder = CreateDialogParamW(m_hInstance, MAKEINTRESOURCEW(IDD_TAB_SHREDDER), m_hTabControl, ShredderDlgProc, (LPARAM)this);
    m_hTabBrowser  = CreateDialogParamW(m_hInstance, MAKEINTRESOURCEW(IDD_TAB_BROWSER), m_hTabControl, BrowserDlgProc, (LPARAM)this);
    m_hTabRecovery = CreateDialogParamW(m_hInstance, MAKEINTRESOURCEW(IDD_TAB_RECOVERY), m_hTabControl, RecoveryDlgProc, (LPARAM)this);
    m_hTabStartup  = CreateDialogParamW(m_hInstance, MAKEINTRESOURCEW(IDD_TAB_STARTUP), m_hTabControl, StartupDlgProc, (LPARAM)this);
    m_hTabAnalyzer = CreateDialogParamW(m_hInstance, MAKEINTRESOURCEW(IDD_TAB_ANALYZER), m_hTabControl, AnalyzerDlgProc, (LPARAM)this);
    m_hTabSettings = CreateDialogParamW(m_hInstance, MAKEINTRESOURCEW(IDD_TAB_SETTINGS), m_hTabControl, SettingsDlgProc, (LPARAM)this);

    ClearMaxTheme::Apply(m_hWnd);
    ResizeTabs();
    OnTabChanged();
}

void MainWindow::ResizeTabs() {
    RECT rcClient;
    GetClientRect(m_hTabControl, &rcClient);
    // 탭 스트립 아래 전체를 페이지가 채워 고전 탭 프레임 테두리가 보이지 않게 한다.
    int stripBottom = 0;
    RECT rcItem;
    if (TabCtrl_GetItemRect(m_hTabControl, 0, &rcItem)) stripBottom = rcItem.bottom + 6;
    if (stripBottom <= 0 || stripBottom >= rcClient.bottom) {
        RECT rcAdj = rcClient;
        TabCtrl_AdjustRect(m_hTabControl, FALSE, &rcAdj);
        stripBottom = rcAdj.top;
    }
    HWND tabs[] = { m_hTabPrograms, m_hTabShredder, m_hTabBrowser, m_hTabRecovery, m_hTabStartup, m_hTabAnalyzer, m_hTabSettings };
    for (int i = 0; i < 7; ++i) {
        if (tabs[i]) SetWindowPos(tabs[i], NULL, 0, stripBottom, rcClient.right, rcClient.bottom - stripBottom, SWP_NOZORDER);
    }
}

void MainWindow::OnTabChanged() {
    int sel = TabCtrl_GetCurSel(m_hTabControl);
    HWND tabs[] = { m_hTabPrograms, m_hTabShredder, m_hTabBrowser, m_hTabRecovery, m_hTabStartup, m_hTabAnalyzer, m_hTabSettings };
    
    for (int i = 0; i < 7; ++i) {
        ShowWindow(tabs[i], (i == sel) ? SW_SHOW : SW_HIDE);
    }

    if (sel == 0 && m_needProgRefreshOnTab && m_hTabPrograms) {
        m_needProgRefreshOnTab = false;
        ULONGLONG now = GetTickCount64();
        if (now - m_lastProgRefreshTick >= 1000) {
            m_lastProgRefreshTick = now;
            HWND hList = GetDlgItem(m_hTabPrograms, IDC_LIST_PROGRAMS);
            if (hList) {
                PopulateProgramsList(hList);
            }
        }
    }
}

// -----------------------------------------------------------------------------
// Programs Tab
// -----------------------------------------------------------------------------
INT_PTR CALLBACK MainWindow::ProgramsDlgProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    MainWindow* pThis = nullptr;
    if (message == WM_INITDIALOG) {
        pThis = (MainWindow*)lParam;
        SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)pThis);
        
        HWND hList = GetDlgItem(hWnd, IDC_LIST_PROGRAMS);
        ListView_SetExtendedListViewStyle(hList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
        
        LVCOLUMNW lvc;
        lvc.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT | LVCF_SUBITEM;
        lvc.fmt = LVCFMT_LEFT;
        
        const wchar_t* colNames[] = { L"Name", L"Publisher", L"Version", L"Size", L"Install Date", L"Last Used", L"Ghost?" };
        int colWidths[] = { 200, 120, 80, 80, 90, 90, 50 };
        
        for (int i = 0; i < 7; ++i) {
            lvc.iSubItem = i;
            lvc.cx = colWidths[i];
            lvc.pszText = (LPWSTR)colNames[i];
            lvc.fmt = (i == 3) ? LVCFMT_RIGHT : LVCFMT_LEFT;
            ListView_InsertColumn(hList, i, &lvc);
        }
        
        ListView_SetImageList(hList, pThis->m_hProgImageList, LVSIL_SMALL);
        pThis->PopulateProgramsList(hList);
        UpdateHeaderSortArrow(hList, pThis->m_sortColumn, pThis->m_sortAscending);
        ClearMaxTheme::Apply(hWnd);
        
        return (INT_PTR)TRUE;
    } else {
        pThis = (MainWindow*)GetWindowLongPtr(hWnd, GWLP_USERDATA);
    }

    if (pThis) return pThis->HandleProgramsMessage(hWnd, message, wParam, lParam);
    return (INT_PTR)FALSE;
}

struct ProgDateResult {
    int epoch;
    size_t progIdx;
    std::wstring date;
};

struct StoreUninstallResult {
    bool success;
    std::wstring name;
    std::wstring error;
};

INT_PTR MainWindow::HandleProgramsMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    { INT_PTR themeResult = 0; if (ClearMaxTheme::HandleMessage(hWnd, message, wParam, lParam, themeResult)) return themeResult; }
    if (message == WM_SIZE) {
        if (wParam != SIZE_MINIMIZED) {
            RECT rcClient; GetClientRect(hWnd, &rcClient);
            int w = rcClient.right, h = rcClient.bottom;
            
            RECT rDLU = { 10, 30, 40, 120 }; MapDialogRect(hWnd, &rDLU);
            int m10 = rDLU.left, m30 = rDLU.top, m40 = rDLU.right, m120 = rDLU.bottom;

            HWND hSearch = GetDlgItem(hWnd, IDC_EDIT_PROG_SEARCH);
            if (hSearch) {
                RECT rcS; GetWindowRect(hSearch, &rcS); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcS, 2);
                SetWindowPos(hSearch, NULL, 0, 0, w - rcS.left - m10, rcS.bottom - rcS.top, SWP_NOMOVE | SWP_NOZORDER);
            }
            HWND hList = GetDlgItem(hWnd, IDC_LIST_PROGRAMS);
            if (hList) {
                RECT rcL; GetWindowRect(hList, &rcL); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcL, 2);
                SetWindowPos(hList, NULL, 0, 0, w - rcL.left - m10, h - rcL.top - m40, SWP_NOMOVE | SWP_NOZORDER);
            }
            
            int btnY = h - m30;
            HWND hBtnRefresh = GetDlgItem(hWnd, IDC_BTN_PROG_REFRESH);
            if (hBtnRefresh) {
                RECT rcB; GetWindowRect(hBtnRefresh, &rcB); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcB, 2);
                SetWindowPos(hBtnRefresh, NULL, rcB.left, btnY, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }
            
            HWND hBtnForce = GetDlgItem(hWnd, IDC_BTN_FORCE_REMOVE);
            if (hBtnForce) {
                RECT rcF; GetWindowRect(hBtnForce, &rcF); int fW = rcF.right - rcF.left;
                SetWindowPos(hBtnForce, NULL, w - m10 - fW, btnY, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }
            
            HWND hBtnUn = GetDlgItem(hWnd, IDC_BTN_UNINSTALL);
            if (hBtnUn) {
                RECT rcU; GetWindowRect(hBtnUn, &rcU); int uW = rcU.right - rcU.left;
                HWND hF = GetDlgItem(hWnd, IDC_BTN_FORCE_REMOVE);
                RECT rcF; GetWindowRect(hF, &rcF); int fW = rcF.right - rcF.left;
                SetWindowPos(hBtnUn, NULL, w - m10 - fW - m10 - uW, btnY, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }
        }
        return (INT_PTR)TRUE;
    } else if (message == WM_COMMAND) {
        int wmId = LOWORD(wParam);
        if (wmId == IDC_BTN_UNINSTALL || wmId == IDC_BTN_FORCE_REMOVE || wmId == 1005) {
            HWND hList = GetDlgItem(hWnd, IDC_LIST_PROGRAMS);
            int sel = ListView_GetNextItem(hList, -1, LVNI_SELECTED);
            if (sel != -1 && sel < (int)m_programs.size()) {
                // Get the real index from item data because of filtering/sorting
                LVITEMW lvi;
                lvi.mask = LVIF_PARAM;
                lvi.iItem = sel;
                lvi.iSubItem = 0;
                ListView_GetItem(hList, &lvi);
                int realIndex = (int)lvi.lParam;

                if (realIndex >= 0 && realIndex < (int)m_programs.size()) {
                    // 참조가 아닌 복사본 사용: 확인 창(MessageBox)이 닫힐 때
                    // WM_ACTIVATE 새로고침이 m_programs를 교체해 참조가 무효가 될 수 있음
                    const ProgramInfo info = m_programs[realIndex];
                    if (wmId == IDC_BTN_UNINSTALL) {
                        if (!info.packageFullName.empty()) {
                            // 스토어 앱은 삭제 창 없이 바로 지워지므로 먼저 확인
                            std::wstring msg = L"'" + info.displayName + L"' 앱을 삭제하시겠습니까?";
                            if (MessageBoxW(hWnd, msg.c_str(), L"앱 삭제", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                                ProgramInfo storeInfo = info;
                                HWND hTab = hWnd;
                                RegistryMgr::uninstallStorePackage(storeInfo,
                                    [hTab, storeInfo](bool success, const std::wstring& error) {
                                        auto* pRes = new StoreUninstallResult{ success, storeInfo.displayName, error };
                                        PostMessageW(hTab, WM_STORE_UNINSTALL_DONE, 0, (LPARAM)pRes);
                                    });
                            }
                        } else if (RegistryMgr::isUninstallerMissing(info)) {
                            // 파일 없이 레지스트리만 남은 항목: 목록에서만 제거
                            std::wstring msg = L"'" + info.displayName + L"'은(는) 설치 파일이 없어 삭제 프로그램을 실행할 수 없습니다.\n목록에서 이 항목만 제거하시겠습니까?";
                            if (MessageBoxW(hWnd, msg.c_str(), L"항목 제거", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                                if (RegistryMgr::removeGhostEntry(info)) {
                                    PopulateProgramsList(hList);
                                } else {
                                    MessageBoxW(hWnd, L"항목을 제거하지 못했습니다.", L"오류", MB_OK | MB_ICONERROR);
                                }
                            }
                        } else if (RegistryMgr::uninstallProgram(info, nullptr)) {
                            MessageBoxW(hWnd, L"삭제 관리자가 실행되었습니다.\n삭제가 완료되면 '확인'을 눌러 목록을 새로고침 하세요.", L"알림", MB_OK | MB_ICONINFORMATION);
                            PopulateProgramsList(hList);
                        } else {
                            std::wstring msg = L"삭제 프로그램을 실행하지 못했습니다.\n목록에서 '" + info.displayName + L"' 항목만 제거하시겠습니까?";
                            if (MessageBoxW(hWnd, msg.c_str(), L"항목 제거", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                                if (RegistryMgr::removeGhostEntry(info)) {
                                    PopulateProgramsList(hList);
                                } else {
                                    MessageBoxW(hWnd, L"항목을 제거하지 못했습니다.", L"오류", MB_OK | MB_ICONERROR);
                                }
                            }
                        }
                    } else if (wmId == IDC_BTN_FORCE_REMOVE) {
                        if (!info.packageFullName.empty()) {
                            MessageBoxW(hWnd, L"스토어 앱은 강제 삭제할 수 없습니다.\n'일반 제거'로 삭제하세요.", L"알림", MB_OK | MB_ICONINFORMATION);
                            return (INT_PTR)TRUE;
                        }
                        if (MessageBoxW(hWnd, L"정말로 이 항목을 레지스트리 및 디스크에서 강제로 삭제하시겠습니까?", L"경고", MB_YESNO | MB_ICONWARNING) == IDYES) {
                            bool rebootRequired = false;
                            bool needSafeMode = false;
                            std::wstring resolvedPath;
                            std::vector<std::wstring> services;

                            if (RegistryMgr::forceRemoveProgram(info, rebootRequired, needSafeMode, resolvedPath, services)) {
                                if (needSafeMode && !resolvedPath.empty()) {
                                    int ret = MessageBoxW(hWnd,
                                        L"해당 프로그램의 백그라운드 서비스 또는 보안 드라이버가 시스템을 점유하고 있어 일반 삭제가 차단되었습니다.\n\n"
                                        L"[초강력 1회성 안전모드 자동 삭제]를 진행하시겠습니까?\n\n"
                                        L"• PC가 1회 안전모드로 자동 부팅하여 대상을 완전 소멸시킵니다.\n"
                                        L"• 소멸 즉시 자동으로 정상 모드로 재부팅되어 원래 화면으로 돌아옵니다.",
                                        L"보안 잠금 감지 - 안전모드 자동 삭제 권장", MB_YESNO | MB_ICONQUESTION);

                                    if (ret == IDYES) {
                                        if (RegistryMgr::scheduleSafeModePurge(resolvedPath, services)) {
                                            if (MessageBoxW(hWnd,
                                                L"안전모드 자동 삭제가 예약되었습니다.\n지금 즉시 재부팅하시겠습니까?\n\n(작업 중인 모든 문서를 저장해 주세요.)",
                                                L"재부팅 확인", MB_YESNO | MB_ICONWARNING) == IDYES) {

                                                SHELLEXECUTEINFOW sei = { sizeof(sei) };
                                                sei.lpVerb = L"runas";
                                                sei.lpFile = L"shutdown.exe";
                                                sei.lpParameters = L"/r /t 0 /f";
                                                sei.nShow = SW_HIDE;
                                                ShellExecuteExW(&sei);
                                            }
                                        } else {
                                            MessageBoxW(hWnd, L"안전모드 부팅 예약에 실패했습니다.", L"오류", MB_OK | MB_ICONERROR);
                                        }
                                    } else if (rebootRequired) {
                                        MessageBoxW(hWnd, L"일부 잠긴 파일은 시스템 부팅 전 삭제로 예약되었습니다.\n다음 재부팅 시 삭제됩니다.", L"알림", MB_OK);
                                    }
                                } else if (rebootRequired) {
                                    MessageBoxW(hWnd, L"일부 잠긴 파일은 시스템 부팅 전 삭제로 예약되었습니다.\n다음 재부팅 시 완전히 삭제됩니다.", L"알림", MB_OK);
                                } else {
                                    MessageBoxW(hWnd, L"프로그램 및 관련 파일이 완전히 삭제되었습니다.", L"알림", MB_OK);
                                }
                                PopulateProgramsList(hList);
                                if (m_hTabStartup) {
                                    HWND hStartupList = GetDlgItem(m_hTabStartup, IDC_LIST_STARTUP);
                                    if (hStartupList) PopulateStartupList(hStartupList);
                                }
                            } else {
                                MessageBoxW(hWnd, L"삭제 실패.", L"오류", MB_OK | MB_ICONERROR);
                            }
                        }
                    } else if (wmId == 1005) {
                        std::wstring path = info.installLocation;
                        if (path.empty() && !info.uninstallString.empty()) {
                            std::wstring exe = info.uninstallString;
                            if (exe.front() == L'"') {
                                size_t pos = exe.find(L'"', 1);
                                if (pos != std::wstring::npos) exe = exe.substr(1, pos - 1);
                            } else {
                                size_t exePos = exe.find(L".exe");
                                if (exePos != std::wstring::npos) exe = exe.substr(0, exePos + 4);
                            }
                            size_t lastSlash = exe.find_last_of(L"\\/");
                            if (lastSlash != std::wstring::npos) {
                                path = exe.substr(0, lastSlash);
                            }
                        }
                        if (!path.empty()) {
                            ShellExecuteW(NULL, L"explore", path.c_str(), NULL, NULL, SW_SHOWNORMAL);
                        } else {
                            MessageBoxW(hWnd, L"설치 폴더 경로를 찾을 수 없습니다.", L"알림", MB_OK);
                        }
                    }
                }
            } else {
                MessageBoxW(hWnd, L"프로그램을 선택해주세요.", L"알림", MB_OK);
            }
        } else if (wmId == IDC_BTN_PROG_REFRESH) {
            m_bUpdatingPrograms = true;
            SetDlgItemTextW(hWnd, IDC_EDIT_PROG_SEARCH, L"");
            m_bUpdatingPrograms = false;
            PopulateProgramsList(GetDlgItem(hWnd, IDC_LIST_PROGRAMS));
        } else if (HIWORD(wParam) == EN_CHANGE && wmId == IDC_EDIT_PROG_SEARCH) {
            if (!m_bUpdatingPrograms) {
                wchar_t searchBuf[256];
                GetDlgItemTextW(hWnd, IDC_EDIT_PROG_SEARCH, searchBuf, 256);
                FilterProgramsList(GetDlgItem(hWnd, IDC_LIST_PROGRAMS), searchBuf);
            }
        }
    } else if (message == WM_NOTIFY) {
        LPNMHDR lpnmh = (LPNMHDR)lParam;
        if (lpnmh->idFrom == IDC_LIST_PROGRAMS) {
            if (lpnmh->code == NM_RCLICK) {
                POINT pt;
                GetCursorPos(&pt);
                ShowProgramsContextMenu(hWnd, pt);
            } else if (lpnmh->code == LVN_COLUMNCLICK) {
                LPNMLISTVIEW pnmv = (LPNMLISTVIEW)lParam;
                if (m_sortColumn == pnmv->iSubItem) {
                    m_sortAscending = !m_sortAscending;
                } else {
                    m_sortColumn = pnmv->iSubItem;
                    m_sortAscending = true;
                }
                ListView_SortItems(lpnmh->hwndFrom, MainWindow::ListViewCompareProc, (LPARAM)this);
                UpdateHeaderSortArrow(lpnmh->hwndFrom, m_sortColumn, m_sortAscending);
            }
        }
    } else if (message == WM_UPDATE_PROG_DATE) {
        ProgDateResult* pRes = (ProgDateResult*)lParam;
        if (pRes) {
            if (pRes->epoch == m_dateFetchEpoch.load() && pRes->progIdx < m_programs.size()) {
                m_programs[pRes->progIdx].lastUsedDate = pRes->date;
                const auto& prog = m_programs[pRes->progIdx];
                std::wstring key = !prog.packageFullName.empty() ? (L"MSIX:" + prog.packageFullName) : (prog.registryKeyPath.empty() ? (prog.displayName + L"|" + prog.displayVersion) : prog.registryKeyPath);
                m_progCache[key].lastUsedDate = pRes->date;

                HWND hList = GetDlgItem(hWnd, IDC_LIST_PROGRAMS);
                int count = ListView_GetItemCount(hList);
                for (int r = 0; r < count; ++r) {
                    LVITEMW lvi = {0};
                    lvi.mask = LVIF_PARAM;
                    lvi.iItem = r;
                    lvi.iSubItem = 0;
                    ListView_GetItem(hList, &lvi);
                    if (lvi.lParam == (LPARAM)pRes->progIdx) {
                        ListView_SetItemText(hList, r, 5, (LPWSTR)pRes->date.c_str());
                        break;
                    }
                }
            }
            delete pRes;
        }
        return (INT_PTR)TRUE;
    } else if (message == WM_STORE_UNINSTALL_DONE) {
        StoreUninstallResult* pRes = (StoreUninstallResult*)lParam;
        if (pRes) {
            HWND hList = GetDlgItem(hWnd, IDC_LIST_PROGRAMS);
            if (hList) PopulateProgramsList(hList);
            if (pRes->success) {
                std::wstring msg = L"'" + pRes->name + L"' 앱이 삭제되었습니다.";
                MessageBoxW(hWnd, msg.c_str(), L"알림", MB_OK | MB_ICONINFORMATION);
            } else {
                std::wstring msg = L"'" + pRes->name + L"' 앱을 삭제하지 못했습니다.";
                if (!pRes->error.empty()) msg += L"\n" + pRes->error;
                MessageBoxW(hWnd, msg.c_str(), L"오류", MB_OK | MB_ICONERROR);
            }
            delete pRes;
        }
        return (INT_PTR)TRUE;
    }
    return (INT_PTR)FALSE;
}

void MainWindow::UpdateHeaderSortArrow(HWND hList, int sortCol, bool ascending) {
    HWND hHeader = ListView_GetHeader(hList);
    if (!hHeader) return;
    int colCount = Header_GetItemCount(hHeader);
    for (int i = 0; i < colCount; ++i) {
        HDITEMW hdi = { 0 };
        hdi.mask = HDI_FORMAT;
        if (Header_GetItem(hHeader, i, &hdi)) {
            hdi.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
            if (i == sortCol && sortCol != -1) {
                hdi.fmt |= (ascending ? HDF_SORTUP : HDF_SORTDOWN);
            }
            Header_SetItem(hHeader, i, &hdi);
        }
    }
}

int CALLBACK MainWindow::ListViewCompareProc(LPARAM lParam1, LPARAM lParam2, LPARAM lParamSort) {
    MainWindow* pThis = (MainWindow*)lParamSort;
    if (lParam1 < 0 || lParam1 >= pThis->m_programs.size() || 
        lParam2 < 0 || lParam2 >= pThis->m_programs.size()) return 0;
        
    const ProgramInfo& a = pThis->m_programs[lParam1];
    const ProgramInfo& b = pThis->m_programs[lParam2];
    
    int result = 0;
    switch (pThis->m_sortColumn) {
        case 0: result = a.displayName.compare(b.displayName); break;
        case 1: result = a.publisher.compare(b.publisher); break;
        case 2: result = a.displayVersion.compare(b.displayVersion); break;
        case 3: result = (a.estimatedSize > b.estimatedSize) ? 1 : (a.estimatedSize < b.estimatedSize ? -1 : 0); break;
        case 4: 
        {
            bool aEmpty = a.installDate.empty();
            bool bEmpty = b.installDate.empty();
            if (aEmpty && bEmpty) {
                result = a.displayName.compare(b.displayName);
            } else if (aEmpty) {
                return 1; // 날짜 없는 항목은 항상 아래로
            } else if (bEmpty) {
                return -1; // 날짜 없는 항목은 항상 아래로
            } else {
                result = a.installDate.compare(b.installDate);
                if (result == 0) {
                    result = a.displayName.compare(b.displayName);
                }
            }
            break;
        }
        case 5: 
        {
            bool aEmpty = a.lastUsedDate.empty();
            bool bEmpty = b.lastUsedDate.empty();
            if (aEmpty && bEmpty) {
                result = a.displayName.compare(b.displayName);
            } else if (aEmpty) {
                return 1; // 날짜 없는 항목은 항상 아래로
            } else if (bEmpty) {
                return -1; // 날짜 없는 항목은 항상 아래로
            } else {
                result = a.lastUsedDate.compare(b.lastUsedDate);
                if (result == 0) {
                    result = a.displayName.compare(b.displayName);
                }
            }
            break;
        }
        case 6: result = (a.isGhost == b.isGhost) ? 0 : (a.isGhost ? 1 : -1); break;
    }
    
    return pThis->m_sortAscending ? result : -result;
}

namespace {
    std::wstring TrimSpacesAndQuotes(const std::wstring& str) {
        if (str.empty()) return L"";
        size_t first = 0;
        while (first < str.size() && (iswspace(str[first]) || str[first] == L'"')) {
            first++;
        }
        size_t last = str.size();
        while (last > first && (iswspace(str[last - 1]) || str[last - 1] == L'"')) {
            last--;
        }
        return str.substr(first, last - first);
    }

    std::wstring ExpandEnv(const std::wstring& str) {
        if (str.empty()) return L"";
        wchar_t expanded[MAX_PATH * 2] = { 0 };
        DWORD len = ExpandEnvironmentStringsW(str.c_str(), expanded, ARRAYSIZE(expanded));
        return (len > 0 && len < ARRAYSIZE(expanded)) ? expanded : str;
    }

    HICON ExtractIconFromSpec(const std::wstring& rawSpec) {
        if (rawSpec.empty()) return NULL;

        std::wstring spec = rawSpec;
        while (!spec.empty() && iswspace(spec.front())) spec.erase(spec.begin());
        while (!spec.empty() && iswspace(spec.back())) spec.pop_back();
        if (spec.empty()) return NULL;

        int iconIndex = 0;
        std::wstring cleanPath = spec;

        // 전체가 따옴표로 감싸진 경우 제거
        if (cleanPath.size() >= 2 && cleanPath.front() == L'"' && cleanPath.back() == L'"') {
            cleanPath = cleanPath.substr(1, cleanPath.size() - 2);
        }

        // 쉼표 뒤 인덱스 분리
        size_t commaPos = cleanPath.find_last_of(L',');
        if (commaPos != std::wstring::npos) {
            std::wstring idxPart = cleanPath.substr(commaPos + 1);
            while (!idxPart.empty() && (iswspace(idxPart.front()) || idxPart.front() == L'"')) idxPart.erase(idxPart.begin());
            while (!idxPart.empty() && (iswspace(idxPart.back()) || idxPart.back() == L'"')) idxPart.pop_back();

            bool isNum = !idxPart.empty();
            for (size_t i = 0; i < idxPart.size(); ++i) {
                if (i == 0 && idxPart[i] == L'-') continue;
                if (!iswdigit(idxPart[i])) { isNum = false; break; }
            }

            if (isNum) {
                iconIndex = _wtoi(idxPart.c_str());
                cleanPath = cleanPath.substr(0, commaPos);
            }
        }

        cleanPath = TrimSpacesAndQuotes(cleanPath);
        cleanPath = ExpandEnv(cleanPath);
        if (cleanPath.empty()) return NULL;

        HICON hIcon = NULL;
        // 1. PrivateExtractIconsW (16x16)
        UINT uExtracted = PrivateExtractIconsW(cleanPath.c_str(), iconIndex, 16, 16, &hIcon, NULL, 1, LR_LOADFROMFILE);
        if (uExtracted > 0 && hIcon != NULL) {
            return hIcon;
        }

        // 2. ExtractIconExW
        if (ExtractIconExW(cleanPath.c_str(), iconIndex, NULL, &hIcon, 1) > 0 && hIcon != NULL) {
            return hIcon;
        }

        // 3. SHGetFileInfoW
        SHFILEINFOW sfi = { 0 };
        if (SHGetFileInfoW(cleanPath.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_SMALLICON) && sfi.hIcon != NULL) {
            return sfi.hIcon;
        }

        // 4. .ico 파일 직접 로드
        std::wstring lowerPath = cleanPath;
        std::transform(lowerPath.begin(), lowerPath.end(), lowerPath.begin(), ::towlower);
        if (lowerPath.size() >= 4 && lowerPath.substr(lowerPath.size() - 4) == L".ico") {
            hIcon = (HICON)LoadImageW(NULL, cleanPath.c_str(), IMAGE_ICON, 16, 16, LR_LOADFROMFILE);
            if (hIcon) return hIcon;
        }

        return NULL;
    }

    HICON FindDirectoryIconForProgram(const std::wstring& installDir, const std::wstring& displayName) {
        if (installDir.empty()) return NULL;

        std::wstring dir = ExpandEnv(installDir);
        dir = TrimSpacesAndQuotes(dir);

        std::error_code ec;
        if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) return NULL;

        std::wstring lowerName = displayName;
        std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), ::towlower);
        size_t bitPos = lowerName.find(L" 64-bit");
        if (bitPos != std::wstring::npos) lowerName = lowerName.substr(0, bitPos);
        bitPos = lowerName.find(L" (x64)");
        if (bitPos != std::wstring::npos) lowerName = lowerName.substr(0, bitPos);

        std::wstring bestExe = L"";
        std::wstring fallbackExe = L"";
        std::wstring bestIco = L"";

        for (const auto& entry : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec)) continue;

            std::wstring filename = entry.path().filename().wstring();
            std::wstring fnLower = filename;
            std::transform(fnLower.begin(), fnLower.end(), fnLower.begin(), ::towlower);

            size_t subLen = (lowerName.size() < 4) ? lowerName.size() : 4;
            if (fnLower.size() > 4 && fnLower.substr(fnLower.size() - 4) == L".ico") {
                if (bestIco.empty()) bestIco = entry.path().wstring();
                if (!lowerName.empty() && fnLower.find(lowerName.substr(0, subLen)) != std::wstring::npos) {
                    bestIco = entry.path().wstring();
                }
            } else if (fnLower.size() > 4 && fnLower.substr(fnLower.size() - 4) == L".exe") {
                if (fnLower.find(L"unins") != std::wstring::npos ||
                    fnLower.find(L"update") != std::wstring::npos ||
                    fnLower.find(L"crash") != std::wstring::npos ||
                    fnLower.find(L"setup") != std::wstring::npos ||
                    fnLower.find(L"helper") != std::wstring::npos) {
                    continue;
                }

                if (fallbackExe.empty()) fallbackExe = entry.path().wstring();

                if (!lowerName.empty() && fnLower.find(lowerName.substr(0, subLen)) != std::wstring::npos) {
                    bestExe = entry.path().wstring();
                    break;
                }
            }
        }

        if (!bestIco.empty()) {
            HICON hIcon = (HICON)LoadImageW(NULL, bestIco.c_str(), IMAGE_ICON, 16, 16, LR_LOADFROMFILE);
            if (hIcon) return hIcon;
        }

        std::wstring targetExe = !bestExe.empty() ? bestExe : fallbackExe;
        if (!targetExe.empty()) {
            return ExtractIconFromSpec(targetExe);
        }

        return NULL;
    }

    struct StartMenuShortcut {
        std::wstring path;
        std::wstring stemLower;
    };
    static std::vector<StartMenuShortcut> s_startMenuShortcuts;
    static bool s_startMenuCacheBuilt = false;

    void BuildStartMenuCache(bool forceRefresh = false) {
        if (s_startMenuCacheBuilt && !forceRefresh) return;
        s_startMenuShortcuts.clear();

        int csidls[2] = { CSIDL_COMMON_PROGRAMS, CSIDL_PROGRAMS };
        for (int csidl : csidls) {
            wchar_t szPath[MAX_PATH];
            if (FAILED(SHGetFolderPathW(NULL, csidl, NULL, 0, szPath))) continue;

            std::error_code ec;
            for (const auto& entry : fs::recursive_directory_iterator(szPath, fs::directory_options::skip_permission_denied, ec)) {
                if (ec) break;
                if (!entry.is_regular_file(ec)) continue;

                std::wstring ext = entry.path().extension().wstring();
                std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
                if (ext != L".lnk") continue;

                StartMenuShortcut sc;
                sc.path = entry.path().wstring();
                sc.stemLower = entry.path().stem().wstring();
                std::transform(sc.stemLower.begin(), sc.stemLower.end(), sc.stemLower.begin(), ::towlower);
                s_startMenuShortcuts.push_back(std::move(sc));
            }
        }
        s_startMenuCacheBuilt = true;
    }

    HICON FindStartMenuIconForProgram(const std::wstring& displayName, const std::wstring& installLocation) {
        if (displayName.empty()) return NULL;
        BuildStartMenuCache(false);

        std::wstring lowerName = displayName;
        std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), ::towlower);
        size_t bitPos = lowerName.find(L" 64-bit");
        if (bitPos != std::wstring::npos) lowerName = lowerName.substr(0, bitPos);
        bitPos = lowerName.find(L" (x64)");
        if (bitPos != std::wstring::npos) lowerName = lowerName.substr(0, bitPos);

        std::wstring lowerInstall = installLocation;
        std::transform(lowerInstall.begin(), lowerInstall.end(), lowerInstall.begin(), ::towlower);
        if (!lowerInstall.empty() && (lowerInstall.back() == L'\\' || lowerInstall.back() == L'/')) {
            lowerInstall.pop_back();
        }

        // 1단계: 바로가기 파일명 매칭 (디스크 I/O 없이 순수 메모리 비교)
        for (const auto& sc : s_startMenuShortcuts) {
            if (sc.stemLower == lowerName || sc.stemLower.find(lowerName) != std::wstring::npos || lowerName.find(sc.stemLower) != std::wstring::npos) {
                SHFILEINFOW sfi = { 0 };
                if (SHGetFileInfoW(sc.path.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_SMALLICON) && sfi.hIcon != NULL) {
                    return sfi.hIcon;
                }
            }
        }

        // 2단계: 파일명으로 못 찾았을 때만 installLocation과 바로가기 대상(target) 매칭 (지연 로딩)
        if (!lowerInstall.empty()) {
            for (const auto& sc : s_startMenuShortcuts) {
                std::wstring target = StartupMgr::resolveShortcutTarget(sc.path);
                std::wstring targetLower = target;
                std::transform(targetLower.begin(), targetLower.end(), targetLower.begin(), ::towlower);
                if (!targetLower.empty() && targetLower.find(lowerInstall) == 0) {
                    SHFILEINFOW sfi = { 0 };
                    if (SHGetFileInfoW(sc.path.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_SMALLICON) && sfi.hIcon != NULL) {
                        return sfi.hIcon;
                    }
                }
            }
        }
        return NULL;
    }

    HICON ExtractIconFromUninstallString(const std::wstring& uninstStr) {
        if (uninstStr.empty()) return NULL;

        std::wstring str = TrimSpacesAndQuotes(ExpandEnv(uninstStr));
        std::wstring lowerStr = str;
        std::transform(lowerStr.begin(), lowerStr.end(), lowerStr.begin(), ::towlower);

        if (lowerStr.find(L"msiexec") != std::wstring::npos) return NULL;

        std::wstring targetExe = L"";
        if (str.front() == L'"') {
            size_t nextQ = str.find(L'"', 1);
            if (nextQ != std::wstring::npos) {
                targetExe = str.substr(1, nextQ - 1);
            }
        } else {
            size_t exePos = lowerStr.find(L".exe");
            if (exePos != std::wstring::npos) {
                targetExe = str.substr(0, exePos + 4);
            }
        }

        if (!targetExe.empty()) {
            targetExe = TrimSpacesAndQuotes(ExpandEnv(targetExe));
            std::error_code ec;
            if (fs::exists(targetExe, ec) && !fs::is_directory(targetExe, ec)) {
                return ExtractIconFromSpec(targetExe);
            }
        }
        return NULL;
    }
}

void MainWindow::PopulateProgramsList(HWND hList) {
    // 0. 함수 진입 즉시 이전 백그라운드 스레드 즉각 중단!
    int epoch = ++m_dateFetchEpoch;

    if (ImageList_GetImageCount(m_hProgImageList) == 0) {
        HICON hDefaultIcon = LoadIconW(NULL, IDI_APPLICATION);
        ImageList_AddIcon(m_hProgImageList, hDefaultIcon);
    }
    const int defaultIconIdx = 0;

    // 1. 레지스트리에서 최신 설치 목록 로드 (0.02초)
    std::vector<ProgramInfo> newPrograms = RegistryMgr::getInstalledPrograms();
    std::vector<size_t> dateFetchIndices;

    // 2. m_progCache 대조 (변경 없는 항목은 0 디스크 I/O로 즉각 재사용)
    for (size_t idx = 0; idx < newPrograms.size(); ++idx) {
        auto& prog = newPrograms[idx];
        std::wstring key = !prog.packageFullName.empty() ? (L"MSIX:" + prog.packageFullName) : (prog.registryKeyPath.empty() ? (prog.displayName + L"|" + prog.displayVersion) : prog.registryKeyPath);

        auto it = m_progCache.find(key);
        bool reused = false;
        if (it != m_progCache.end()) {
            const auto& cached = it->second;
            if (cached.displayVersion == prog.displayVersion &&
                cached.displayIcon == prog.displayIcon &&
                cached.installLocation == prog.installLocation &&
                cached.uninstallString == prog.uninstallString &&
                cached.iconIndex >= 0) {

                prog.iconIndex = cached.iconIndex;
                prog.lastUsedDate = cached.lastUsedDate;
                prog.isGhost = cached.isGhost;
                reused = true;
            }
        }

        if (!reused) {
            HICON hIcon = NULL;

            // 1. DisplayIcon에서 추출
            if (!prog.displayIcon.empty()) {
                hIcon = ExtractIconFromSpec(prog.displayIcon);
            }

            // 2. Fallback: installLocation 디렉터리 내 검색
            if (!hIcon && !prog.installLocation.empty()) {
                hIcon = FindDirectoryIconForProgram(prog.installLocation, prog.displayName);
            }

            // 3. Fallback: 시작 메뉴 바로가기 검색 (메모리 캐시 순회)
            if (!hIcon) {
                hIcon = FindStartMenuIconForProgram(prog.displayName, prog.installLocation);
            }

            // 4. Fallback: uninstallString에서 추출
            if (!hIcon && !prog.uninstallString.empty()) {
                hIcon = ExtractIconFromUninstallString(prog.uninstallString);
            }

            if (hIcon != NULL) {
                prog.iconIndex = ImageList_AddIcon(m_hProgImageList, hIcon);
                DestroyIcon(hIcon);
            } else {
                prog.iconIndex = defaultIconIdx;
            }

            CachedProgData cdata;
            cdata.iconIndex = prog.iconIndex;
            cdata.lastUsedDate = prog.lastUsedDate;
            cdata.isGhost = prog.isGhost;
            cdata.displayVersion = prog.displayVersion;
            cdata.displayIcon = prog.displayIcon;
            cdata.installLocation = prog.installLocation;
            cdata.uninstallString = prog.uninstallString;
            m_progCache[key] = std::move(cdata);
        }

        if (prog.lastUsedDate.empty()) {
            dateFetchIndices.push_back(idx);
        }
    }

    struct DateFetchTask {
        size_t progIdx;
        std::wstring installLocation;
        std::wstring uninstallString;
    };
    std::vector<DateFetchTask> tasks;
    tasks.reserve(dateFetchIndices.size());
    for (size_t progIdx : dateFetchIndices) {
        tasks.push_back({ progIdx, newPrograms[progIdx].installLocation, newPrograms[progIdx].uninstallString });
    }

    m_programs = std::move(newPrograms);

    wchar_t searchBuf[256] = {0};
    GetDlgItemTextW(GetParent(hList), IDC_EDIT_PROG_SEARCH, searchBuf, 256);
    FilterProgramsList(hList, searchBuf);

    if (!tasks.empty()) {
        HWND hTabProg = m_hTabPrograms;
        std::thread([this, hTabProg, epoch, tasks = std::move(tasks)]() {
            for (const auto& task : tasks) {
                if (m_dateFetchEpoch.load() != epoch) break;

                std::wstring date = RegistryMgr::fetchLastUsedDate(task.installLocation, task.uninstallString);
                if (!date.empty()) {
                    if (m_dateFetchEpoch.load() != epoch) break;
                    ProgDateResult* pRes = new ProgDateResult{ epoch, task.progIdx, std::move(date) };
                    PostMessageW(hTabProg, WM_UPDATE_PROG_DATE, 0, (LPARAM)pRes);
                }
            }
        }).detach();
    }
}

void MainWindow::FilterProgramsList(HWND hList, const std::wstring& filter) {
    SendMessageW(hList, WM_SETREDRAW, FALSE, 0);

    int topIndex = ListView_GetTopIndex(hList);
    int selItem = ListView_GetNextItem(hList, -1, LVNI_SELECTED);
    std::wstring selName;
    if (selItem != -1) {
        wchar_t buf[256] = {0};
        ListView_GetItemText(hList, selItem, 0, buf, 256);
        selName = buf;
    }

    ListView_DeleteAllItems(hList);
    
    std::wstring lowerFilter = filter;
    std::transform(lowerFilter.begin(), lowerFilter.end(), lowerFilter.begin(), ::towlower);
    
    int row = 0;
    for (size_t i = 0; i < m_programs.size(); ++i) {
        const auto& prog = m_programs[i];
        
        std::wstring nameLower = prog.displayName;
        std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(), ::towlower);
        
        if (!lowerFilter.empty() && nameLower.find(lowerFilter) == std::wstring::npos) {
            continue; // Skip if filter doesn't match
        }
        
        LVITEMW lvi = {0};
        lvi.mask = LVIF_TEXT | LVIF_PARAM | LVIF_IMAGE;
        lvi.iItem = row;
        lvi.iSubItem = 0;
        lvi.iImage = prog.iconIndex;
        lvi.pszText = (LPWSTR)prog.displayName.c_str();
        lvi.lParam = static_cast<LPARAM>(i); // Store original index
        ListView_InsertItem(hList, &lvi);
        
        ListView_SetItemText(hList, row, 1, (LPWSTR)prog.publisher.c_str());
        ListView_SetItemText(hList, row, 2, (LPWSTR)prog.displayVersion.c_str());
        
        auto formatWithCommas = [](DWORD value) -> std::wstring {
            std::wstring s = std::to_wstring(value);
            int n = (int)s.length() - 3;
            while (n > 0) {
                s.insert(n, L",");
                n -= 3;
            }
            return s;
        };

        std::wstring sizeStr = L"";
        if (prog.estimatedSize > 0) {
            sizeStr = formatWithCommas(prog.estimatedSize) + L" KB";
        }
        
        std::wstring dateStr = prog.installDate;
        if (dateStr.length() == 8) {
            dateStr = dateStr.substr(0, 4) + L"-" + dateStr.substr(4, 2) + L"-" + dateStr.substr(6, 2);
        }
        
        ListView_SetItemText(hList, row, 3, (LPWSTR)sizeStr.c_str());
        ListView_SetItemText(hList, row, 4, (LPWSTR)dateStr.c_str());
        ListView_SetItemText(hList, row, 5, (LPWSTR)prog.lastUsedDate.c_str());
        ListView_SetItemText(hList, row, 6, (LPWSTR)(prog.isGhost ? L"Yes" : L"No"));
        
        row++;
    }

    if (m_sortColumn != -1) {
        ListView_SortItems(hList, MainWindow::ListViewCompareProc, (LPARAM)this);
        UpdateHeaderSortArrow(hList, m_sortColumn, m_sortAscending);
    }

    if (!selName.empty()) {
        int count = ListView_GetItemCount(hList);
        for (int i = 0; i < count; ++i) {
            wchar_t buf[256] = {0};
            ListView_GetItemText(hList, i, 0, buf, 256);
            if (selName == buf) {
                ListView_SetItemState(hList, i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                break;
            }
        }
    }

    if (topIndex > 0) {
        int perPage = ListView_GetCountPerPage(hList);
        int targetBottom = topIndex + perPage - 1;
        int count = ListView_GetItemCount(hList);
        if (targetBottom >= count) targetBottom = count - 1;
        if (targetBottom >= 0) {
            ListView_EnsureVisible(hList, targetBottom, FALSE);
            ListView_EnsureVisible(hList, topIndex, FALSE);
        }
    }

    SendMessageW(hList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hList, NULL, FALSE);
}

void MainWindow::ShowProgramsContextMenu(HWND hWnd, POINT pt) {
    HWND hList = GetDlgItem(hWnd, IDC_LIST_PROGRAMS);
    int sel = ListView_GetNextItem(hList, -1, LVNI_SELECTED);
    if (sel == -1) return;
    
    HMENU hMenu = CreatePopupMenu();
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, IDC_BTN_UNINSTALL, L"일반 제거 (Uninstall)");
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, IDC_BTN_FORCE_REMOVE, L"강제 삭제 (Force Remove)");
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 1005, L"설치 폴더 열기 (Open Folder)");
    
    int ret = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hWnd, NULL);
    DestroyMenu(hMenu);
    
    if (ret != 0) {
        SendMessageW(hWnd, WM_COMMAND, MAKEWPARAM(ret, 0), 0);
    }
}

// -----------------------------------------------------------------------------
// Shredder Tab
// -----------------------------------------------------------------------------
INT_PTR CALLBACK MainWindow::ShredderDlgProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    MainWindow* pThis = nullptr;
    if (message == WM_INITDIALOG) {
        pThis = (MainWindow*)lParam;
        SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)pThis);
        
        // Init Combobox
        HWND hCombo = GetDlgItem(hWnd, IDC_CMB_SHRED_PASSES);
        ComboBox_AddString(hCombo, L"Fast (0 Passes)");
        ComboBox_AddString(hCombo, L"Standard (1 Pass)");
        ComboBox_AddString(hCombo, L"DoD 5220.22-M (3 Passes)");
        ComboBox_AddString(hCombo, L"Gutmann (7 Passes)");
        ComboBox_SetCurSel(hCombo, 1); // Default to 1 pass
        
        // Init Wipe Drive Combobox
        pThis->PopulateDrivesCombo(GetDlgItem(hWnd, IDC_CMB_WIPE_DRIVE));
        CheckDlgButton(hWnd, IDC_CHK_MFT_ONLY, BST_CHECKED);
        ClearMaxTheme::Apply(hWnd);
        
        return (INT_PTR)TRUE;
    } else {
        pThis = (MainWindow*)GetWindowLongPtr(hWnd, GWLP_USERDATA);
    }

    if (pThis) return pThis->HandleShredderMessage(hWnd, message, wParam, lParam);
    return (INT_PTR)FALSE;
}

INT_PTR MainWindow::HandleShredderMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    { INT_PTR themeResult = 0; if (ClearMaxTheme::HandleMessage(hWnd, message, wParam, lParam, themeResult)) return themeResult; }
    if (message == WM_SIZE) {
        if (wParam != SIZE_MINIMIZED) {
            RECT rcClient; GetClientRect(hWnd, &rcClient);
            int w = rcClient.right, h = rcClient.bottom;
            RECT rDLU = { 10, 25, 50, 0 }; MapDialogRect(hWnd, &rDLU);
            int m10 = rDLU.left, m25 = rDLU.top, m50 = rDLU.right;
            RECT rDLU3 = { 0, 2, 10, 0 }; MapDialogRect(hWnd, &rDLU3);
            int m2 = rDLU3.top, gap = rDLU3.right;
            
            HWND hProg = GetDlgItem(hWnd, IDC_PROG_SHRED);
            if (hProg) {
                RECT rcP; GetWindowRect(hProg, &rcP); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcP, 2);
                SetWindowPos(hProg, NULL, rcP.left, h - m25, w - rcP.left - m10, rcP.bottom - rcP.top, SWP_NOZORDER);
            }
            HWND hStop = GetDlgItem(hWnd, IDC_BTN_SHRED_STOP);
            int bw = 75;
            if (hStop) {
                RECT rcS; GetWindowRect(hStop, &rcS); bw = rcS.right - rcS.left;
                SetWindowPos(hStop, NULL, w - m10 - bw, h - m50 + m2, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }
            HWND hPause = GetDlgItem(hWnd, IDC_BTN_SHRED_PAUSE);
            if (hPause) {
                SetWindowPos(hPause, NULL, w - m10 - bw - gap - bw, h - m50 + m2, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }
            HWND hLbl = GetDlgItem(hWnd, IDC_LBL_SHRED_STATUS);
            if (hLbl) {
                RECT rcL; GetWindowRect(hLbl, &rcL); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcL, 2);
                SetWindowPos(hLbl, NULL, rcL.left, h - m50, w - rcL.left - m10 - bw - gap - bw - gap, rcL.bottom - rcL.top, SWP_NOZORDER);
            }
        }
        return (INT_PTR)TRUE;
    } else if (message == WM_COMMAND) {
        int wmId = LOWORD(wParam);
        
        if (wmId == IDC_BTN_SHRED_FILE || wmId == IDC_BTN_SHRED_FOLDER) {
            IFileOpenDialog* pFileOpen;
            if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileOpen)))) {
                if (wmId == IDC_BTN_SHRED_FOLDER) {
                    DWORD dwOptions;
                    pFileOpen->GetOptions(&dwOptions);
                    pFileOpen->SetOptions(dwOptions | FOS_PICKFOLDERS);
                }
                
                if (SUCCEEDED(pFileOpen->Show(hWnd))) {
                    IShellItem* pItem;
                    if (SUCCEEDED(pFileOpen->GetResult(&pItem))) {
                        PWSTR pszFilePath;
                        if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath))) {
                            std::wstring path = pszFilePath;
                            CoTaskMemFree(pszFilePath);
                            
                            int sel = ComboBox_GetCurSel(GetDlgItem(hWnd, IDC_CMB_SHRED_PASSES));
                            ShredPass passes = ShredPass::Pass_1;
                            if (sel == 0) passes = ShredPass::Pass_0;
                            else if (sel == 2) passes = ShredPass::Pass_3;
                            else if (sel == 3) passes = ShredPass::Pass_7;

                            std::wstring confirmMsg = L"정말로 다음 항목을 복구 불가능하게 파쇄하시겠습니까?\n" + path;
                            if (MessageBoxW(hWnd, confirmMsg.c_str(), L"경고", MB_YESNO | MB_ICONWARNING) == IDYES) {
                                m_cancelShred = false;
                                m_pauseShred = false;
                                EnableWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_FILE), FALSE);
                                EnableWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_FOLDER), FALSE);
                                EnableWindow(GetDlgItem(hWnd, IDC_BTN_WIPE_FREESPACE), FALSE);
                                ShowWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_PAUSE), SW_SHOW);
                                ShowWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_STOP), SW_SHOW);
                                SetDlgItemTextW(hWnd, IDC_BTN_SHRED_PAUSE, L"일시정지");
                                
                                std::thread([this, hWnd, path, passes, wmId]() {
                                    auto cancelCheck = [this]() -> bool {
                                        while (m_pauseShred) {
                                            if (m_cancelShred) return true;
                                            std::this_thread::sleep_for(std::chrono::milliseconds(100));
                                        }
                                        return m_cancelShred;
                                    };
                                    
                                    FileShredder::shredPath(path, passes, [hWnd](int p, const std::wstring&) {
                                        SendDlgItemMessage(hWnd, IDC_PROG_SHRED, PBM_SETPOS, p, 0);
                                    }, cancelCheck);
                                    
                                    if (m_cancelShred) MessageBoxW(hWnd, L"파쇄 작업이 취소되었습니다.", L"알림", MB_OK);
                                    else MessageBoxW(hWnd, L"파쇄 완료.", L"알림", MB_OK);
                                    
                                    SendDlgItemMessage(hWnd, IDC_PROG_SHRED, PBM_SETPOS, 0, 0);
                                    EnableWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_FILE), TRUE);
                                    EnableWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_FOLDER), TRUE);
                                    EnableWindow(GetDlgItem(hWnd, IDC_BTN_WIPE_FREESPACE), TRUE);
                                    ShowWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_PAUSE), SW_HIDE);
                                    ShowWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_STOP), SW_HIDE);
                                }).detach();
                            }
                        }
                        pItem->Release();
                    }
                }
                pFileOpen->Release();
            }
        } else if (wmId == IDC_BTN_WIPE_FREESPACE) {
            HWND hCombo = GetDlgItem(hWnd, IDC_CMB_WIPE_DRIVE);
            int drvSel = ComboBox_GetCurSel(hCombo);
            if (drvSel == CB_ERR) return (INT_PTR)TRUE;

            wchar_t driveStr[256];
            ComboBox_GetLBText(hCombo, drvSel, driveStr);
            std::wstring rawDrive(driveStr);
            std::wstring driveKey = ExtractDrivePath(rawDrive);

            if (IsMtpDevice(driveKey) || IsMtpDevice(rawDrive)) {
                std::wstring msg = L"스마트폰(휴대폰) 빈 공간 삭제 안내:\n\n"
                    L"MTP 프로토콜로 연결된 스마트폰은 디스크 블록 단위의 직접 쓰기가 제한되어 있어 '빈 공간 삭제(Wipe)' 기능이 지원되지 않습니다.\n\n"
                    L"[대안 안내]\n"
                    L"스마트폰 내의 특정 파일 또는 폴더를 영구적으로 파쇄하시려면, 상단의 [파일 파쇄] 또는 [폴더 파쇄] 버튼을 클릭한 후 Windows 탐색기 대화상자에서 해당 스마트폰의 파일/폴더를 직접 선택하여 파쇄해 주시기 바랍니다.";
                MessageBoxW(hWnd, msg.c_str(), L"스마트폰(MTP) 파쇄 안내", MB_OK | MB_ICONINFORMATION);
                return (INT_PTR)TRUE;
            }
            
            bool mftOnly = (IsDlgButtonChecked(hWnd, IDC_CHK_MFT_ONLY) == BST_CHECKED);
            WipeMode mode = mftOnly ? WipeMode::MftOnly : WipeMode::FullWipe;
            
            m_cancelShred = false;
            m_pauseShred = false;
            EnableWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_FILE), FALSE);
            EnableWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_FOLDER), FALSE);
            EnableWindow(GetDlgItem(hWnd, IDC_BTN_WIPE_FREESPACE), FALSE);
            ShowWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_PAUSE), SW_SHOW);
            ShowWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_STOP), SW_SHOW);
            SetDlgItemTextW(hWnd, IDC_BTN_SHRED_PAUSE, L"일시정지");

            std::thread([this, hWnd, driveKey, mode]() {
                auto cancelCheck = [this]() -> bool {
                    while (m_pauseShred) {
                        if (m_cancelShred) return true;
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    }
                    return m_cancelShred;
                };

                auto startTime = std::chrono::steady_clock::now();
                std::vector<std::wstring> drivesToWipe;
                
                if (driveKey == L"ALL") {
                    DWORD drives = GetLogicalDrives();
                    for (int i = 0; i < 26; ++i) {
                        if (drives & (1 << i)) {
                            std::wstring drv = std::wstring(1, (wchar_t)('A' + i)) + L":\\";
                            drivesToWipe.push_back(drv);
                        }
                    }
                } else {
                    drivesToWipe.push_back(driveKey);
                }
                
                int totalDrives = static_cast<int>(drivesToWipe.size());
                if (totalDrives == 0) return;
                
                int currentDriveIndex = 0;
                
                for (const auto& drv : drivesToWipe) {
                    if (m_cancelShred) break;
                    auto progressCb = [hWnd, drv, currentDriveIndex, totalDrives, startTime](int p) {
                        int overallProgress = (currentDriveIndex * 100 + p) / totalDrives;
                        
                        auto now = std::chrono::steady_clock::now();
                        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - startTime).count();
                        
                        std::wstring etaStr = L"계산 중...";
                        if (overallProgress > 0) {
                            int totalExpected = static_cast<int>((elapsed * 100) / overallProgress);
                            int remaining = totalExpected - static_cast<int>(elapsed);
                            if (remaining < 0) remaining = 0;
                            
                            int mins = remaining / 60;
                            int secs = remaining % 60;
                            etaStr = L"약 " + std::to_wstring(mins) + L"분 " + std::to_wstring(secs) + L"초";
                        }
                        
                        std::wstring statusStr = L"[" + drv + L"] 빈 공간 삭제 중...\n전체 진행률: " + std::to_wstring(overallProgress) + L"% (남은 시간: " + etaStr + L")";
                        
                        SendDlgItemMessage(hWnd, IDC_PROG_SHRED, PBM_SETPOS, overallProgress, 0);
                        SetDlgItemTextW(hWnd, IDC_LBL_SHRED_STATUS, statusStr.c_str());
                    };
                    
                    FileShredder::wipeFreeSpace(drv, mode, progressCb, cancelCheck);
                    currentDriveIndex++;
                }
                
                if (m_cancelShred) MessageBoxW(hWnd, L"빈 공간 삭제 작업이 취소되었습니다.", L"알림", MB_OK);
                else MessageBoxW(hWnd, L"빈 공간 삭제 완료.", L"알림", MB_OK);

                SetDlgItemTextW(hWnd, IDC_LBL_SHRED_STATUS, L"대기 중");
                SendDlgItemMessage(hWnd, IDC_PROG_SHRED, PBM_SETPOS, 0, 0);
                
                EnableWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_FILE), TRUE);
                EnableWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_FOLDER), TRUE);
                EnableWindow(GetDlgItem(hWnd, IDC_BTN_WIPE_FREESPACE), TRUE);
                ShowWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_PAUSE), SW_HIDE);
                ShowWindow(GetDlgItem(hWnd, IDC_BTN_SHRED_STOP), SW_HIDE);
            }).detach();
        } else if (wmId == IDC_BTN_SHRED_PAUSE) {
            m_pauseShred = !m_pauseShred;
            SetDlgItemTextW(hWnd, IDC_BTN_SHRED_PAUSE, m_pauseShred ? L"계속" : L"일시정지");
        } else if (wmId == IDC_BTN_SHRED_STOP) {
            m_cancelShred = true;
            m_pauseShred = false; // resume so it can exit
        }
    }
    return (INT_PTR)FALSE;
}

// -----------------------------------------------------------------------------
// Browser Cleaner Tab
// -----------------------------------------------------------------------------
INT_PTR CALLBACK MainWindow::BrowserDlgProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    MainWindow* pThis = nullptr;
    if (message == WM_INITDIALOG) {
        pThis = (MainWindow*)lParam;
        SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)pThis);
        
        CheckDlgButton(hWnd, IDC_CHK_CHROME, BST_CHECKED);
        CheckDlgButton(hWnd, IDC_CHK_EDGE, BST_CHECKED);
        CheckDlgButton(hWnd, IDC_CHK_HISTORY, BST_CHECKED);
        ClearMaxTheme::Apply(hWnd);
        return (INT_PTR)TRUE;
    } else {
        pThis = (MainWindow*)GetWindowLongPtr(hWnd, GWLP_USERDATA);
    }

    if (pThis) return pThis->HandleBrowserMessage(hWnd, message, wParam, lParam);
    return (INT_PTR)FALSE;
}

INT_PTR MainWindow::HandleBrowserMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    { INT_PTR themeResult = 0; if (ClearMaxTheme::HandleMessage(hWnd, message, wParam, lParam, themeResult)) return themeResult; }
    if (message == WM_SIZE) {
        if (wParam != SIZE_MINIMIZED) {
            RECT rcClient; GetClientRect(hWnd, &rcClient);
            RECT rDLU = { 10, 20, 0, 0 }; MapDialogRect(hWnd, &rDLU);
            HWND hProg = GetDlgItem(hWnd, IDC_PROG_BROWSER);
            if (hProg) {
                RECT rcP; GetWindowRect(hProg, &rcP); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcP, 2);
                SetWindowPos(hProg, NULL, rcP.left, rcClient.bottom - rDLU.top, rcClient.right - rcP.left - rDLU.left, rcP.bottom - rcP.top, SWP_NOZORDER);
            }
        }
        return (INT_PTR)TRUE;
    } else if (message == WM_COMMAND && LOWORD(wParam) == IDC_BTN_CLEAN_ALL) {
        std::vector<BrowserType> browsers;
        if (IsDlgButtonChecked(hWnd, IDC_CHK_CHROME) == BST_CHECKED) browsers.push_back(BrowserType::Chrome);
        if (IsDlgButtonChecked(hWnd, IDC_CHK_EDGE) == BST_CHECKED) browsers.push_back(BrowserType::Edge);
        if (IsDlgButtonChecked(hWnd, IDC_CHK_FIREFOX) == BST_CHECKED) browsers.push_back(BrowserType::Firefox);
        
        std::vector<BrowserDataType> dataTypes;
        if (IsDlgButtonChecked(hWnd, IDC_CHK_CACHE) == BST_CHECKED) dataTypes.push_back(BrowserDataType::Cache);
        if (IsDlgButtonChecked(hWnd, IDC_CHK_COOKIES) == BST_CHECKED) dataTypes.push_back(BrowserDataType::Cookies);
        if (IsDlgButtonChecked(hWnd, IDC_CHK_HISTORY) == BST_CHECKED) dataTypes.push_back(BrowserDataType::History);
        if (IsDlgButtonChecked(hWnd, IDC_CHK_DOWNLOADS) == BST_CHECKED) dataTypes.push_back(BrowserDataType::Downloads);
        
        bool cleanTemp = (IsDlgButtonChecked(hWnd, IDC_CHK_SYS_TEMP) == BST_CHECKED);
        bool cleanPrefetch = (IsDlgButtonChecked(hWnd, IDC_CHK_SYS_PREFETCH) == BST_CHECKED);
        bool cleanRecycle = (IsDlgButtonChecked(hWnd, IDC_CHK_SYS_RECYCLEBIN) == BST_CHECKED);
        bool cleanLogs = (IsDlgButtonChecked(hWnd, IDC_CHK_SYS_LOGS) == BST_CHECKED);

        if (browsers.empty() && dataTypes.empty() && !cleanTemp && !cleanPrefetch && !cleanRecycle && !cleanLogs) {
            MessageBoxW(hWnd, L"최소 하나 이상의 최적화 항목을 선택해주세요.", L"알림", MB_OK | MB_ICONWARNING);
            return (INT_PTR)TRUE;
        }

        EnableWindow(GetDlgItem(hWnd, IDC_BTN_CLEAN_ALL), FALSE);
        
        std::thread([this, hWnd, browsers, dataTypes, cleanTemp, cleanPrefetch, cleanRecycle, cleanLogs]() {
            int taskCount = browsers.size();
            if (cleanTemp) taskCount++;
            if (cleanPrefetch) taskCount++;
            if (cleanRecycle) taskCount++;
            if (cleanLogs) taskCount++;
            
            if (taskCount == 0) return;
            
            int currentTask = 0;
            auto updateProgress = [&](int taskProgress) {
                int overallProgress = (currentTask * 100 + taskProgress) / taskCount;
                SendDlgItemMessage(hWnd, IDC_PROG_BROWSER, PBM_SETPOS, overallProgress, 0);
            };

            for (auto b : browsers) {
                BrowserCleaner::cleanBrowserData(b, dataTypes, ShredPass::Pass_1, updateProgress);
                currentTask++;
            }
            
            if (cleanTemp) {
                SystemCleaner::cleanTempFiles(ShredPass::Pass_1, updateProgress);
                currentTask++;
            }
            if (cleanPrefetch) {
                SystemCleaner::cleanPrefetch(ShredPass::Pass_1, updateProgress);
                currentTask++;
            }
            if (cleanRecycle) {
                SystemCleaner::emptyRecycleBin(ShredPass::Pass_1, updateProgress);
                currentTask++;
            }
            if (cleanLogs) {
                SystemCleaner::cleanSystemLogs(ShredPass::Pass_1, updateProgress);
                currentTask++;
            }
            SendDlgItemMessage(hWnd, IDC_PROG_BROWSER, PBM_SETPOS, 100, 0);
            std::wstring doneMsg = L"최적화 작업이 완료되었습니다.";
            MessageBoxW(hWnd, doneMsg.c_str(), L"알림", MB_OK | MB_ICONINFORMATION);
            EnableWindow(GetDlgItem(hWnd, IDC_BTN_CLEAN_ALL), TRUE);
            SendDlgItemMessage(hWnd, IDC_PROG_BROWSER, PBM_SETPOS, 0, 0);

        }).detach();
    }
    return (INT_PTR)FALSE;
}

// -----------------------------------------------------------------------------
// Recovery Tab
// -----------------------------------------------------------------------------
INT_PTR CALLBACK MainWindow::RecoveryDlgProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    MainWindow* pThis = nullptr;
    if (message == WM_INITDIALOG) {
        pThis = (MainWindow*)lParam;
        SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)pThis);
        
        pThis->PopulateDrivesCombo(GetDlgItem(hWnd, IDC_CMB_DRIVE));
        
        HWND hTree = GetDlgItem(hWnd, IDC_TREE_RECOVERY);
        ClearMaxTheme::Apply(hWnd);
        
        return (INT_PTR)TRUE;
    } else {
        pThis = (MainWindow*)GetWindowLongPtr(hWnd, GWLP_USERDATA);
    }

    if (pThis) {
        if (message == WM_NOTIFY) {
            LPNMHDR lpnmh = (LPNMHDR)lParam;
            if (lpnmh->idFrom == IDC_TREE_RECOVERY) {
                if (lpnmh->code == NM_CUSTOMDRAW) {
                    LPNMTVCUSTOMDRAW pNMTVCD = (LPNMTVCUSTOMDRAW)lParam;
                    switch (pNMTVCD->nmcd.dwDrawStage) {
                    case CDDS_PREPAINT:
                        return CDRF_NOTIFYITEMDRAW;
                    case CDDS_ITEMPREPAINT: {
                        HTREEITEM hItem = (HTREEITEM)pNMTVCD->nmcd.dwItemSpec;
                        TVITEMW tvi;
                        tvi.mask = TVIF_PARAM;
                        tvi.hItem = hItem;
                        TreeView_GetItem(GetDlgItem(hWnd, IDC_TREE_RECOVERY), &tvi);
                        
                        if (tvi.lParam != -1) { // It's a file
                            int index = (int)tvi.lParam;
                            if (index >= 0 && index < pThis->m_recoveredFiles.size()) {
                                const auto& rf = pThis->m_recoveredFiles[index];
                                if (rf.recoverability == L"High") {
                                    pNMTVCD->clrText = RGB(0, 128, 0); // Green
                                } else if (rf.recoverability == L"Low") {
                                    pNMTVCD->clrText = RGB(128, 128, 0); // Yellow/Olive
                                } else {
                                    pNMTVCD->clrText = RGB(255, 0, 0); // Red
                                }
                            }
                        } else {
                            // Folder
                            pNMTVCD->clrText = RGB(0, 0, 0); // Black
                        }
                        return CDRF_DODEFAULT;
                    }
                    }
                } else if (lpnmh->code == NM_RCLICK) {
                    POINT pt;
                    GetCursorPos(&pt);
                    pThis->ShowRecoveryContextMenu(hWnd, pt);
                }
            }
        }
        return pThis->HandleRecoveryMessage(hWnd, message, wParam, lParam);
    }
    return (INT_PTR)FALSE;
}

INT_PTR MainWindow::HandleRecoveryMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    { INT_PTR themeResult = 0; if (ClearMaxTheme::HandleMessage(hWnd, message, wParam, lParam, themeResult)) return themeResult; }
    if (message == WM_SIZE) {
        if (wParam != SIZE_MINIMIZED) {
            RECT rcClient; GetClientRect(hWnd, &rcClient);
            int w = rcClient.right, h = rcClient.bottom;
            RECT rDLU = { 10, 65, 55, 31 }; MapDialogRect(hWnd, &rDLU);
            int m10 = rDLU.left, m65 = rDLU.top, m55 = rDLU.right, m31 = rDLU.bottom;
            RECT rDLU2 = { 18, 0, 0, 0 }; MapDialogRect(hWnd, &rDLU2);
            int m18 = rDLU2.left;

            HWND hSearch = GetDlgItem(hWnd, IDC_EDIT_REC_SEARCH);
            if (hSearch) {
                RECT rcS; GetWindowRect(hSearch, &rcS); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcS, 2);
                SetWindowPos(hSearch, NULL, 0, 0, w - rcS.left - m10, rcS.bottom - rcS.top, SWP_NOMOVE | SWP_NOZORDER);
            }
            HWND hTree = GetDlgItem(hWnd, IDC_TREE_RECOVERY);
            if (hTree) {
                RECT rcT; GetWindowRect(hTree, &rcT); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcT, 2);
                SetWindowPos(hTree, NULL, 0, 0, w - rcT.left - m10, h - rcT.top - m65, SWP_NOMOVE | SWP_NOZORDER);
            }
            
            RECT rDLU3 = { 0, 2, 10, 0 }; MapDialogRect(hWnd, &rDLU3);
            int m2 = rDLU3.top, gap = rDLU3.right;
            HWND hStop = GetDlgItem(hWnd, IDC_BTN_REC_STOP);
            int bw = 75;
            if (hStop) {
                RECT rcS; GetWindowRect(hStop, &rcS); bw = rcS.right - rcS.left;
                SetWindowPos(hStop, NULL, w - m10 - bw, h - m55 + m2, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }
            HWND hPause = GetDlgItem(hWnd, IDC_BTN_REC_PAUSE);
            if (hPause) {
                SetWindowPos(hPause, NULL, w - m10 - bw - gap - bw, h - m55 + m2, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }
            HWND hLbl = GetDlgItem(hWnd, IDC_LBL_REC_STATUS);
            if (hLbl) {
                RECT rcL; GetWindowRect(hLbl, &rcL); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcL, 2);
                SetWindowPos(hLbl, NULL, rcL.left, h - m55, w - rcL.left - m10 - bw - gap - bw - gap, rcL.bottom - rcL.top, SWP_NOZORDER);
            }
            HWND hProg = GetDlgItem(hWnd, IDC_PROG_REC);
            if (hProg) {
                RECT rcP; GetWindowRect(hProg, &rcP); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcP, 2);
                SetWindowPos(hProg, NULL, rcP.left, h - m31, w - rcP.left - m10, rcP.bottom - rcP.top, SWP_NOZORDER);
            }
            HWND hBtn = GetDlgItem(hWnd, IDC_BTN_RECOVER);
            if (hBtn) {
                RECT rcB; GetWindowRect(hBtn, &rcB); int btnW = rcB.right - rcB.left;
                SetWindowPos(hBtn, NULL, w - m10 - btnW, h - m18, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }
        }
        return (INT_PTR)TRUE;
    } else if (message == WM_COMMAND) {
        int wmId = LOWORD(wParam);
        if (wmId == IDC_BTN_SCAN) {
            HWND hCombo = GetDlgItem(hWnd, IDC_CMB_DRIVE);
            int sel = ComboBox_GetCurSel(hCombo);
            if (sel == CB_ERR) return (INT_PTR)TRUE;
            
            wchar_t driveStr[256];
            ComboBox_GetLBText(hCombo, sel, driveStr);
            std::wstring rawDrive(driveStr);
            std::wstring driveKey = ExtractDrivePath(rawDrive);

            if (IsMtpDevice(driveKey) || IsMtpDevice(rawDrive)) {
                std::wstring msg = L"스마트폰(휴대폰) 파일 복구 안내:\n\n"
                    L"안드로이드 및 iOS 스마트폰은 OS 자체 보안 및 파일시스템 보호 정책으로 인해 USB MTP 연결 상태에서 PC를 통한 로우 섹터(MFT/FAT 블록) 직접 복구가 제한됩니다.\n\n"
                    L"[권장 복구 방법]\n"
                    L"1. 외장 SD 카드의 파일 복구:\n"
                    L"   스마트폰에서 SD 카드를 분리한 후 PC의 SD 카드 리더기 또는 USB 리더기에 직접 연결하시면 clearMax에서 파일 복구 스캔이 정상 작동합니다.\n\n"
                    L"2. 내부 저장소의 파일 복구:\n"
                    L"   스마트폰 제조사 공식 백업/복원 도구(삼성 Smart Switch 등) 또는 안드로이드 디버깅(ADB) 기반 전용 복구 솔루션을 이용해 주시기 바랍니다.";
                MessageBoxW(hWnd, msg.c_str(), L"스마트폰(MTP) 복구 안내", MB_OK | MB_ICONINFORMATION);
                return (INT_PTR)TRUE;
            }
            
            m_cancelRecovery = false;
            m_pauseRecovery = false;
            EnableWindow(GetDlgItem(hWnd, IDC_BTN_SCAN), FALSE);
            EnableWindow(GetDlgItem(hWnd, IDC_BTN_RECOVER), FALSE);
            ShowWindow(GetDlgItem(hWnd, IDC_BTN_REC_PAUSE), SW_SHOW);
            ShowWindow(GetDlgItem(hWnd, IDC_BTN_REC_STOP), SW_SHOW);
            SetDlgItemTextW(hWnd, IDC_BTN_REC_PAUSE, L"일시정지");

            TreeView_DeleteAllItems(GetDlgItem(hWnd, IDC_TREE_RECOVERY));
            SetDlgItemTextW(hWnd, IDC_LBL_REC_STATUS, L"Scanning...");
            
            std::thread([this, hWnd, driveKey]() {
                auto cancelCheck = [this]() -> bool {
                    while (m_pauseRecovery) {
                        if (m_cancelRecovery) return true;
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    }
                    return m_cancelRecovery;
                };

                m_recoveredFiles.clear();
                
                auto startTime = std::chrono::steady_clock::now();
                std::vector<std::wstring> drivesToScan;
                
                if (driveKey == L"ALL") {
                    DWORD drives = GetLogicalDrives();
                    for (int i = 0; i < 26; ++i) {
                        if (drives & (1 << i)) {
                            std::wstring drv = std::wstring(1, (wchar_t)('A' + i)) + L":\\";
                            drivesToScan.push_back(drv);
                        }
                    }
                } else {
                    drivesToScan.push_back(driveKey);
                }
                
                int totalDrives = static_cast<int>(drivesToScan.size());
                if (totalDrives == 0) return;
                
                int currentDriveIndex = 0;
                
                for (const auto& drv : drivesToScan) {
                    auto progressCallback = [hWnd, drv, currentDriveIndex, totalDrives, startTime](int p, const std::wstring& msg) {
                        int overallProgress = (currentDriveIndex * 100 + p) / totalDrives;
                        
                        auto now = std::chrono::steady_clock::now();
                        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - startTime).count();
                        
                        std::wstring etaStr = L"계산 중...";
                        if (overallProgress > 0) {
                            int totalExpected = static_cast<int>((elapsed * 100) / overallProgress);
                            int remaining = totalExpected - static_cast<int>(elapsed);
                            if (remaining < 0) remaining = 0;
                            
                            int mins = remaining / 60;
                            int secs = remaining % 60;
                            etaStr = L"약 " + std::to_wstring(mins) + L"분 " + std::to_wstring(secs) + L"초";
                        }
                        
                        std::wstring cleanMsg = msg;
                        if (cleanMsg.empty()) cleanMsg = L"스캔 진행 중...";
                        
                        std::wstring statusStr = L"[" + drv + L"] " + cleanMsg + L"\n전체 진행률: " + std::to_wstring(overallProgress) + L"% (남은 시간: " + etaStr + L")";
                        
                        SendDlgItemMessage(hWnd, IDC_PROG_REC, PBM_SETPOS, overallProgress, 0);
                        SetDlgItemTextW(hWnd, IDC_LBL_REC_STATUS, statusStr.c_str());
                    };
                    
                    NtfsRecovery ntfs;
                    if (!ntfs.scanDrive(drv, m_recoveredFiles, progressCallback, cancelCheck)) {
                        FatRecovery fat;
                        fat.scanDrive(drv, m_recoveredFiles, progressCallback, cancelCheck);
                    }
                    
                    if (m_cancelRecovery) break;
                    currentDriveIndex++;
                }
                
                // Sort by recoverability
                std::sort(m_recoveredFiles.begin(), m_recoveredFiles.end(), [](const RecoverableFile& a, const RecoverableFile& b) {
                    if (a.recoverability == L"High" && b.recoverability != L"High") return true;
                    return false;
                });
                
                PopulateRecoveryTree(GetDlgItem(hWnd, IDC_TREE_RECOVERY));
                EnableWindow(GetDlgItem(hWnd, IDC_BTN_SCAN), TRUE);
                if (m_cancelRecovery) {
                    SetDlgItemTextW(hWnd, IDC_LBL_REC_STATUS, L"스캔 작업이 취소되었습니다.");
                } else {
                    SetDlgItemTextW(hWnd, IDC_LBL_REC_STATUS, (std::to_wstring(m_recoveredFiles.size()) + L" files found.").c_str());
                }
                
                SendDlgItemMessage(hWnd, IDC_PROG_REC, PBM_SETPOS, 0, 0);
                EnableWindow(GetDlgItem(hWnd, IDC_BTN_SCAN), TRUE);
                EnableWindow(GetDlgItem(hWnd, IDC_BTN_RECOVER), TRUE);
                ShowWindow(GetDlgItem(hWnd, IDC_BTN_REC_PAUSE), SW_HIDE);
                ShowWindow(GetDlgItem(hWnd, IDC_BTN_REC_STOP), SW_HIDE);
            }).detach();
        } else if (wmId == IDC_BTN_REC_PAUSE) {
            m_pauseRecovery = !m_pauseRecovery;
            SetDlgItemTextW(hWnd, IDC_BTN_REC_PAUSE, m_pauseRecovery ? L"계속" : L"일시정지");
        } else if (wmId == IDC_BTN_REC_STOP) {
            m_cancelRecovery = true;
            m_pauseRecovery = false; // resume so it can exit
        } else if (wmId == IDC_BTN_RECOVER) {
            HWND hTree = GetDlgItem(hWnd, IDC_TREE_RECOVERY);
            HTREEITEM hItem = TreeView_GetSelection(hTree);
            if (!hItem) return (INT_PTR)TRUE;
            
            TVITEMW tvi;
            tvi.mask = TVIF_PARAM;
            tvi.hItem = hItem;
            TreeView_GetItem(hTree, &tvi);
            
            if (tvi.lParam == -1) return (INT_PTR)TRUE; // Folder
            int sel = (int)tvi.lParam;
            
            if (sel >= 0 && sel < (int)m_recoveredFiles.size()) {
                const auto& rf = m_recoveredFiles[sel];
                
                IFileOpenDialog* pFolderOpen;
                if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, IID_IFileOpenDialog, reinterpret_cast<void**>(&pFolderOpen)))) {
                    DWORD dwOptions;
                    pFolderOpen->GetOptions(&dwOptions);
                    pFolderOpen->SetOptions(dwOptions | FOS_PICKFOLDERS);
                    
                    if (SUCCEEDED(pFolderOpen->Show(hWnd))) {
                        IShellItem* pItem;
                        if (SUCCEEDED(pFolderOpen->GetResult(&pItem))) {
                            PWSTR pszFolderPath;
                            if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFolderPath))) {
                                std::wstring destFolder = pszFolderPath;
                                CoTaskMemFree(pszFolderPath);
                                
                                std::wstring destPath = destFolder + L"\\" + rf.name;
                                
                                // Need original drive path
                                HWND hCombo = GetDlgItem(hWnd, IDC_CMB_DRIVE);
                                int drvSel = ComboBox_GetCurSel(hCombo);
                                wchar_t driveStr[256] = {};
                                ComboBox_GetLBText(hCombo, drvSel, driveStr);
                                std::wstring targetDrive = ExtractDrivePath(driveStr);
                                if (targetDrive == L"ALL" || targetDrive.empty()) {
                                    targetDrive = L"C:\\";
                                }
                                
                                bool recSuccess = false;
                                NtfsRecovery ntfs;
                                if (ntfs.recoverFile(targetDrive, rf, destPath)) {
                                    recSuccess = true;
                                } else {
                                    FatRecovery fat;
                                    if (fat.recoverFile(targetDrive, rf, destPath)) {
                                        recSuccess = true;
                                    }
                                }

                                if (recSuccess) {
                                    MessageBoxW(hWnd, L"파일 복구가 완료되었습니다.", L"성공", MB_OK);
                                } else {
                                    MessageBoxW(hWnd, L"파일 복구에 실패했습니다. (지원되지 않는 파일 시스템이거나 덮어써짐)", L"실패", MB_OK | MB_ICONERROR);
                                }
                            }
                            pItem->Release();
                        }
                    }
                    pFolderOpen->Release();
                }
            }
        } else if (HIWORD(wParam) == EN_CHANGE && wmId == IDC_EDIT_REC_SEARCH) {
            wchar_t searchBuf[256];
            GetDlgItemTextW(hWnd, IDC_EDIT_REC_SEARCH, searchBuf, 256);
            FilterRecoveryTree(GetDlgItem(hWnd, IDC_TREE_RECOVERY), searchBuf);
        }
    }
    return (INT_PTR)FALSE;
}

namespace {
    std::wstring FormatBytesForDrive(uint64_t bytes) {
        const wchar_t* units[] = { L"B", L"KB", L"MB", L"GB", L"TB" };
        int unitIndex = 0;
        double size = (double)bytes;
        while (size >= 1024.0 && unitIndex < 4) {
            size /= 1024.0;
            unitIndex++;
        }
        wchar_t buf[32];
        swprintf(buf, 32, L"%.1f %s", size, units[unitIndex]);
        return buf;
    }

    STORAGE_BUS_TYPE GetDriveBusType(wchar_t driveLetter) {
        wchar_t devPath[16];
        swprintf(devPath, 16, L"\\\\.\\%c:", driveLetter);
        HANDLE hDevice = CreateFileW(devPath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (hDevice == INVALID_HANDLE_VALUE) return BusTypeUnknown;

        STORAGE_PROPERTY_QUERY query = {};
        query.PropertyId = StorageDeviceProperty;
        query.QueryType = PropertyStandardQuery;

        BYTE buffer[1024] = {};
        DWORD bytesReturned = 0;
        STORAGE_BUS_TYPE busType = BusTypeUnknown;

        if (DeviceIoControl(hDevice, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), buffer, sizeof(buffer), &bytesReturned, NULL)) {
            STORAGE_DEVICE_DESCRIPTOR* desc = (STORAGE_DEVICE_DESCRIPTOR*)buffer;
            busType = desc->BusType;
        }
        CloseHandle(hDevice);
        return busType;
    }

    struct MtpDeviceEntry {
        std::wstring friendlyName;
        std::wstring description;
        std::wstring deviceId;
        bool isActive = false;
    };

    bool IsMtpDeviceActive(const std::wstring& deviceId) {
        IPortableDevice* pDevice = nullptr;
        HRESULT hr = CoCreateInstance(CLSID_PortableDeviceFTM, NULL, CLSCTX_INPROC_SERVER, IID_IPortableDevice, (void**)&pDevice);
        if (FAILED(hr) || !pDevice) return false;

        IPortableDeviceValues* pClientInfo = nullptr;
        CoCreateInstance(CLSID_PortableDeviceValues, NULL, CLSCTX_INPROC_SERVER, IID_IPortableDeviceValues, (void**)&pClientInfo);
        if (pClientInfo) {
            pClientInfo->SetStringValue(WPD_CLIENT_NAME, L"clearMax");
        }

        bool active = false;
        hr = pDevice->Open(deviceId.c_str(), pClientInfo);
        if (SUCCEEDED(hr)) {
            IPortableDeviceContent* pContent = nullptr;
            if (SUCCEEDED(pDevice->Content(&pContent)) && pContent) {
                IEnumPortableDeviceObjectIDs* pEnum = nullptr;
                if (SUCCEEDED(pContent->EnumObjects(0, WPD_DEVICE_OBJECT_ID, NULL, &pEnum)) && pEnum) {
                    LPWSTR obj[4];
                    DWORD fetched = 0;
                    if (SUCCEEDED(pEnum->Next(4, obj, &fetched)) && fetched > 0) {
                        active = true;
                        for (DWORD j = 0; j < fetched; ++j) CoTaskMemFree(obj[j]);
                    }
                    pEnum->Release();
                }
                pContent->Release();
            }
            pDevice->Close();
        }
        if (pClientInfo) pClientInfo->Release();
        pDevice->Release();
        return active;
    }

    std::vector<MtpDeviceEntry> EnumerateConnectedMtpDevices() {
        std::vector<MtpDeviceEntry> result;
        IPortableDeviceManager* pDevMgr = nullptr;
        HRESULT hr = CoCreateInstance(CLSID_PortableDeviceManager, NULL, CLSCTX_INPROC_SERVER, IID_IPortableDeviceManager, (void**)&pDevMgr);
        if (SUCCEEDED(hr) && pDevMgr) {
            DWORD count = 0;
            if (SUCCEEDED(pDevMgr->GetDevices(NULL, &count)) && count > 0) {
                std::vector<LPWSTR> deviceIDs(count, nullptr);
                if (SUCCEEDED(pDevMgr->GetDevices(deviceIDs.data(), &count))) {
                    for (DWORD i = 0; i < count; ++i) {
                        if (deviceIDs[i]) {
                            MtpDeviceEntry dev;
                            dev.deviceId = deviceIDs[i];
                            
                            DWORD nameLen = 0;
                            pDevMgr->GetDeviceFriendlyName(deviceIDs[i], NULL, &nameLen);
                            if (nameLen > 0) {
                                std::vector<wchar_t> nameBuf(nameLen + 1, 0);
                                if (SUCCEEDED(pDevMgr->GetDeviceFriendlyName(deviceIDs[i], nameBuf.data(), &nameLen))) {
                                    dev.friendlyName = nameBuf.data();
                                }
                            }
                            if (dev.friendlyName.empty()) {
                                dev.friendlyName = L"휴대폰 (스마트폰)";
                            }

                            DWORD descLen = 0;
                            pDevMgr->GetDeviceDescription(deviceIDs[i], NULL, &descLen);
                            if (descLen > 0) {
                                std::vector<wchar_t> descBuf(descLen + 1, 0);
                                if (SUCCEEDED(pDevMgr->GetDeviceDescription(deviceIDs[i], descBuf.data(), &descLen))) {
                                    dev.description = descBuf.data();
                                }
                            }

                            dev.isActive = IsMtpDeviceActive(dev.deviceId);
                            result.push_back(dev);
                            CoTaskMemFree(deviceIDs[i]);
                        }
                    }
                }
            }
            pDevMgr->Release();
        }

        // 활성 상태인 장치를 최우선으로 정렬
        std::sort(result.begin(), result.end(), [](const MtpDeviceEntry& a, const MtpDeviceEntry& b) {
            return a.isActive && !b.isActive;
        });

        return result;
    }

    std::wstring GetMtpDeviceId(const std::wstring& label) {
        auto devs = EnumerateConnectedMtpDevices();
        // 1순위: 라벨이 매칭되면서 실제 활성 상태인 디바이스
        for (const auto& dev : devs) {
            if (dev.isActive && label.find(dev.friendlyName) != std::wstring::npos) {
                return dev.deviceId;
            }
        }
        // 2순위: 활성 상태인 아무 디바이스
        for (const auto& dev : devs) {
            if (dev.isActive) return dev.deviceId;
        }
        // 3순위: 이름 매칭 디바이스
        for (const auto& dev : devs) {
            if (label.find(dev.friendlyName) != std::wstring::npos) {
                return dev.deviceId;
            }
        }
        if (!devs.empty()) return devs[0].deviceId;
        return L"";
    }
}

std::wstring MainWindow::ExtractDrivePath(const std::wstring& itemText) {
    if (itemText.empty()) return L"";
    if (itemText.find(L"All Drives") != std::wstring::npos || itemText.find(L"모든 드라이브") != std::wstring::npos) {
        return L"ALL";
    }
    if (IsMtpDevice(itemText)) {
        return L"MTP:" + itemText;
    }
    if (itemText.size() >= 2 && itemText[1] == L':') {
        std::wstring driveRoot = itemText.substr(0, 2) + L"\\";
        return driveRoot;
    }
    return itemText;
}

bool MainWindow::IsMtpDevice(const std::wstring& itemText) {
    return itemText.find(L"[휴대폰]") != std::wstring::npos || itemText.find(L"MTP") != std::wstring::npos;
}

void MainWindow::PopulateDrivesCombo(HWND hCombo, bool includeAllDrives) {
    if (!hCombo) return;

    SendMessageW(hCombo, CB_SETDROPPEDWIDTH, 450, 0);

    wchar_t prevSelText[256] = {};
    int curSel = ComboBox_GetCurSel(hCombo);
    if (curSel != CB_ERR) {
        ComboBox_GetLBText(hCombo, curSel, prevSelText);
    }
    std::wstring prevDriveKey = ExtractDrivePath(prevSelText);

    ComboBox_ResetContent(hCombo);

    if (includeAllDrives) {
        ComboBox_AddString(hCombo, L"모든 드라이브 (All Drives)");
    }

    DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (drives & (1 << i)) {
            wchar_t letter = (wchar_t)('A' + i);
            wchar_t rootPath[] = { letter, L':', L'\\', L'\0' };
            UINT type = GetDriveTypeW(rootPath);
            STORAGE_BUS_TYPE busType = GetDriveBusType(letter);

            wchar_t volName[MAX_PATH + 1] = {};
            wchar_t fsName[MAX_PATH + 1] = {};
            GetVolumeInformationW(rootPath, volName, MAX_PATH, NULL, NULL, NULL, fsName, MAX_PATH);

            ULARGE_INTEGER freeBytes, totalBytes, totalFree;
            uint64_t total = 0;
            if (GetDiskFreeSpaceExW(rootPath, &freeBytes, &totalBytes, &totalFree)) {
                total = totalBytes.QuadPart;
            }

            std::wstring typeStr = L"로컬 디스크";
            if (busType == BusTypeUsb || type == DRIVE_REMOVABLE) {
                typeStr = L"USB 드라이브";
            } else if (busType == BusTypeSd) {
                typeStr = L"SD 카드";
            } else if (type == DRIVE_CDROM) {
                typeStr = L"CD/DVD";
            } else if (type == DRIVE_REMOTE) {
                typeStr = L"네트워크 드라이브";
            }

            std::wstring displayLabel = std::wstring(rootPath) + L" [" + typeStr + L"]";
            std::wstring details;
            if (volName[0]) {
                details += volName;
            } else {
                details += typeStr;
            }
            if (fsName[0]) {
                details += L", " + std::wstring(fsName);
            }
            if (total > 0) {
                details += L", " + FormatBytesForDrive(total);
            }
            if (!details.empty()) {
                displayLabel += L" (" + details + L")";
            }

            ComboBox_AddString(hCombo, displayLabel.c_str());
        }
    }

    // WPD / MTP 휴대폰 열거
    auto mtpDevices = EnumerateConnectedMtpDevices();
    for (const auto& dev : mtpDevices) {
        std::wstring phoneLabel = L"[휴대폰] " + dev.friendlyName;
        if (!dev.description.empty() && dev.description != dev.friendlyName) {
            phoneLabel += L" (" + dev.description + L", MTP)";
        } else {
            phoneLabel += L" (MTP 휴대용 장치)";
        }
        ComboBox_AddString(hCombo, phoneLabel.c_str());
    }

    // 이전 선택 복원 시도
    int newSel = 0;
    if (!prevDriveKey.empty()) {
        int count = ComboBox_GetCount(hCombo);
        for (int i = 0; i < count; ++i) {
            wchar_t text[256] = {};
            ComboBox_GetLBText(hCombo, i, text);
            if (ExtractDrivePath(text) == prevDriveKey) {
                newSel = i;
                break;
            }
        }
    }
    ComboBox_SetCurSel(hCombo, newSel);
}

void MainWindow::RefreshAllDriveCombos() {
    if (m_hTabShredder) {
        HWND hCmb = GetDlgItem(m_hTabShredder, IDC_CMB_WIPE_DRIVE);
        if (hCmb) PopulateDrivesCombo(hCmb, true);
    }
    if (m_hTabRecovery) {
        HWND hCmb = GetDlgItem(m_hTabRecovery, IDC_CMB_DRIVE);
        if (hCmb) PopulateDrivesCombo(hCmb, true);
    }
    if (m_hTabAnalyzer) {
        HWND hCmb = GetDlgItem(m_hTabAnalyzer, IDC_CMB_ANALYZER_DRIVE);
        if (hCmb) PopulateDrivesCombo(hCmb, false);
    }
}

static HTREEITEM InsertTreeItem(HWND hTree, HTREEITEM hParent, const std::wstring& text, LPARAM lParam) {
    TVINSERTSTRUCTW tvis = {0};
    tvis.hParent = hParent;
    tvis.hInsertAfter = TVI_LAST;
    tvis.item.mask = TVIF_TEXT | TVIF_PARAM;
    tvis.item.pszText = (LPWSTR)text.c_str();
    tvis.item.lParam = lParam;
    return TreeView_InsertItem(hTree, &tvis);
}

void MainWindow::PopulateRecoveryTree(HWND hTree) {
    TreeView_DeleteAllItems(hTree);
    FilterRecoveryTree(hTree, L"");
}

void MainWindow::FilterRecoveryTree(HWND hTree, const std::wstring& filter) {
    SendMessageW(hTree, WM_SETREDRAW, FALSE, 0);
    TreeView_DeleteAllItems(hTree);
    
    std::wstring lowerFilter = filter;
    std::transform(lowerFilter.begin(), lowerFilter.end(), lowerFilter.begin(), ::towlower);
    
    std::map<std::wstring, HTREEITEM> folderMap;
    
    for (size_t i = 0; i < m_recoveredFiles.size(); ++i) {
        const auto& rf = m_recoveredFiles[i];
        
        std::wstring nameLower = rf.name;
        std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(), ::towlower);
        
        if (!lowerFilter.empty() && nameLower.find(lowerFilter) == std::wstring::npos) {
            continue;
        }
        
        // Split path to create folders
        std::wstring path = rf.fullPath;
        std::wstring currentFolder = L"";
        HTREEITEM hParent = TVI_ROOT;
        
        size_t pos = 0;
        while ((pos = path.find(L'/')) != std::wstring::npos) {
            std::wstring folderName = path.substr(0, pos);
            if (!folderName.empty()) {
                currentFolder += folderName + L"/";
                if (folderMap.find(currentFolder) == folderMap.end()) {
                    hParent = InsertTreeItem(hTree, hParent, folderName, -1);
                    folderMap[currentFolder] = hParent;
                } else {
                    hParent = folderMap[currentFolder];
                }
            }
            path.erase(0, pos + 1);
        }
        
        // Insert file
        std::wstring displayStr = rf.name + L" (" + rf.recoverability + L", " + std::to_wstring(rf.size) + L" bytes)";
        InsertTreeItem(hTree, hParent, displayStr, static_cast<LPARAM>(i));
    }
    
    SendMessageW(hTree, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hTree, NULL, FALSE); // 배경 소거 금지 (깜빡임 방지, GEMINI.md 규칙)
}

void MainWindow::ShowRecoveryContextMenu(HWND hWnd, POINT pt) {
    HWND hTree = GetDlgItem(hWnd, IDC_TREE_RECOVERY);
    
    // Convert to client coordinates to get hit test
    POINT ptClient = pt;
    ScreenToClient(hTree, &ptClient);
    
    TVHITTESTINFO tvht = {0};
    tvht.pt = ptClient;
    HTREEITEM hItem = TreeView_HitTest(hTree, &tvht);
    
    if (hItem) {
        TreeView_SelectItem(hTree, hItem);
        
        TVITEMW tvi;
        tvi.mask = TVIF_PARAM;
        tvi.hItem = hItem;
        TreeView_GetItem(hTree, &tvi);
        
        if (tvi.lParam != -1) { // It's a file
            HMENU hMenu = CreatePopupMenu();
            InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, IDC_BTN_RECOVER, L"선택 항목 복구 (Recover)");
            
            int ret = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hWnd, NULL);
            DestroyMenu(hMenu);
            
            if (ret != 0) {
                SendMessageW(hWnd, WM_COMMAND, MAKEWPARAM(ret, 0), 0);
            }
        }
    }
}

// -----------------------------------------------------------------------------
// Config Dialog (Settings)
// -----------------------------------------------------------------------------
INT_PTR CALLBACK MainWindow::ConfigDlgProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    { INT_PTR themeResult = 0; if (ClearMaxTheme::HandleMessage(hWnd, message, wParam, lParam, themeResult)) return themeResult; }
    if (message == WM_INITDIALOG) {
        HKEY hKey;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\clearMax", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            DWORD val;
            DWORD size = sizeof(DWORD);
            
            auto loadCheck = [&](const wchar_t* name, int id, bool defaultVal) {
                val = 0; size = sizeof(DWORD);
                if (RegQueryValueExW(hKey, name, NULL, NULL, (LPBYTE)&val, &size) == ERROR_SUCCESS)
                    CheckDlgButton(hWnd, id, val ? BST_CHECKED : BST_UNCHECKED);
                else
                    CheckDlgButton(hWnd, id, defaultVal ? BST_CHECKED : BST_UNCHECKED);
            };
            loadCheck(L"CfgHistory", IDC_CHK_CFG_HISTORY, true);
            loadCheck(L"CfgCache", IDC_CHK_CFG_CACHE, false);
            loadCheck(L"CfgCookies", IDC_CHK_CFG_COOKIES, false);
            loadCheck(L"CfgDownloads", IDC_CHK_CFG_DOWNLOADS, false);
            loadCheck(L"CfgSysTemp", IDC_CHK_CFG_SYS_TEMP, true);
            loadCheck(L"CfgSysPrefetch", IDC_CHK_CFG_SYS_PREFETCH, false);
            loadCheck(L"CfgSysRecycleBin", IDC_CHK_CFG_SYS_RECYCLEBIN, true);
            loadCheck(L"CfgSysLogs", IDC_CHK_CFG_SYS_LOGS, false);
            loadCheck(L"CfgAllDrives", IDC_CHK_CFG_ALL_DRIVES, true);
            loadCheck(L"CfgMftOnly", IDC_CHK_CFG_MFT_ONLY, true);
            
            RegCloseKey(hKey);
        } else {
            CheckDlgButton(hWnd, IDC_CHK_CFG_HISTORY, BST_CHECKED);
            CheckDlgButton(hWnd, IDC_CHK_CFG_CACHE, BST_UNCHECKED);
            CheckDlgButton(hWnd, IDC_CHK_CFG_COOKIES, BST_UNCHECKED);
            CheckDlgButton(hWnd, IDC_CHK_CFG_DOWNLOADS, BST_UNCHECKED);
            CheckDlgButton(hWnd, IDC_CHK_CFG_ALL_DRIVES, BST_CHECKED);
            CheckDlgButton(hWnd, IDC_CHK_CFG_MFT_ONLY, BST_CHECKED);
        }
        ClearMaxTheme::Apply(hWnd);
        return (INT_PTR)TRUE;
    } else if (message == WM_COMMAND) {
        if (LOWORD(wParam) == IDC_BTN_SAVE_CONFIG) {
            HKEY hKey;
            if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\clearMax", 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS) {
                auto saveCheck = [&](const wchar_t* name, int id) {
                    DWORD v = IsDlgButtonChecked(hWnd, id) == BST_CHECKED ? 1 : 0;
                    RegSetValueExW(hKey, name, 0, REG_DWORD, (const BYTE*)&v, sizeof(DWORD));
                };
                
                saveCheck(L"CfgHistory", IDC_CHK_CFG_HISTORY);
                saveCheck(L"CfgCache", IDC_CHK_CFG_CACHE);
                saveCheck(L"CfgCookies", IDC_CHK_CFG_COOKIES);
                saveCheck(L"CfgDownloads", IDC_CHK_CFG_DOWNLOADS);
                saveCheck(L"CfgSysTemp", IDC_CHK_CFG_SYS_TEMP);
                saveCheck(L"CfgSysPrefetch", IDC_CHK_CFG_SYS_PREFETCH);
                saveCheck(L"CfgSysRecycleBin", IDC_CHK_CFG_SYS_RECYCLEBIN);
                saveCheck(L"CfgSysLogs", IDC_CHK_CFG_SYS_LOGS);
                saveCheck(L"CfgAllDrives", IDC_CHK_CFG_ALL_DRIVES);
                saveCheck(L"CfgMftOnly", IDC_CHK_CFG_MFT_ONLY);
                
                RegCloseKey(hKey);
            }
            EndDialog(hWnd, LOWORD(wParam));
            return (INT_PTR)TRUE;
        } else if (LOWORD(wParam) == IDCANCEL) {
            EndDialog(hWnd, LOWORD(wParam));
            return (INT_PTR)TRUE;
        }
    } else if (message == WM_CLOSE) {
        EndDialog(hWnd, IDCANCEL);
        return (INT_PTR)TRUE;
    }
    return (INT_PTR)FALSE;
}

bool MainWindow::IsAutoStartEnabled() {
    std::wstring taskName = GetAutoStartTaskName();
    std::wstring cmd = L"schtasks /Query /TN \"" + taskName + L"\"";
    DWORD exitCode = 0;
    if (RunCommandHidden(cmd, exitCode) && exitCode == 0) {
        return true;
    }
    // 마이그레이션 전 레거시 작업 확인
    if (RunCommandHidden(L"schtasks /Query /TN \"clearMax_AutoStart\"", exitCode) && exitCode == 0) {
        return true;
    }
    return false;
}

void MainWindow::ToggleAutoStart(bool enable) {
    CleanLegacyAutoStart();
    std::wstring taskName = GetAutoStartTaskName();

    if (!enable) {
        std::wstring cmd = L"schtasks /Delete /TN \"" + taskName + L"\" /F";
        DWORD exitCode = 0;
        RunCommandHidden(cmd, exitCode);
    } else {
        wchar_t path[MAX_PATH];
        GetModuleFileNameW(NULL, path, MAX_PATH);
        std::wstring exePath = path;
        std::wstring cmd = L"schtasks /Create /TN \"" + taskName + L"\" /TR \"\\\"" + exePath + L"\\\" /autostart\" /SC ONLOGON /RL HIGHEST /F";
        DWORD exitCode = 0;
        RunCommandHidden(cmd, exitCode);
    }
}

// -----------------------------------------------------------------------------
// Settings Tab
// -----------------------------------------------------------------------------
INT_PTR CALLBACK MainWindow::SettingsDlgProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    MainWindow* pThis = nullptr;
    if (message == WM_INITDIALOG) {
        pThis = (MainWindow*)lParam;
        SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)pThis);
        
        if (IsAutoStartEnabled()) {
            CheckDlgButton(hWnd, IDC_CHK_AUTOSTART, BST_CHECKED);
        } else {
            CheckDlgButton(hWnd, IDC_CHK_AUTOSTART, BST_UNCHECKED);
        }
        
        if (RegistryMgr::isContextMenuEnabled()) {
            CheckDlgButton(hWnd, IDC_CHK_CONTEXT_MENU, BST_CHECKED);
        } else {
            CheckDlgButton(hWnd, IDC_CHK_CONTEXT_MENU, BST_UNCHECKED);
        }
        ClearMaxTheme::Apply(hWnd);
        
        return (INT_PTR)TRUE;
    } else {
        pThis = (MainWindow*)GetWindowLongPtr(hWnd, GWLP_USERDATA);
    }

    if (pThis) return pThis->HandleSettingsMessage(hWnd, message, wParam, lParam);
    return (INT_PTR)FALSE;
}

INT_PTR MainWindow::HandleSettingsMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    { INT_PTR themeResult = 0; if (ClearMaxTheme::HandleMessage(hWnd, message, wParam, lParam, themeResult)) return themeResult; }
    if (message == WM_COMMAND) {
        int wmId = LOWORD(wParam);
        if (wmId == IDC_CHK_AUTOSTART) {
            bool enable = (IsDlgButtonChecked(hWnd, IDC_CHK_AUTOSTART) == BST_CHECKED);
            ToggleAutoStart(enable);
        } else if (wmId == IDC_CHK_CONTEXT_MENU) {
            bool enable = (IsDlgButtonChecked(hWnd, IDC_CHK_CONTEXT_MENU) == BST_CHECKED);
            if (!RegistryMgr::setContextMenuEnabled(enable)) {
                MessageBoxW(hWnd, L"권한이 부족하여 메뉴를 추가/제거할 수 없습니다.", L"오류", MB_OK | MB_ICONERROR);
            }
        } else if (wmId == IDC_BTN_CHECK_UPDATE) {
            AiOpenUpdater::CheckAndUpdateAsync(m_hWnd, L"clearmax", L"clearMax", L"1.36");
        }
    }
    return (INT_PTR)FALSE;
}

// -----------------------------------------------------------------------------
// Startup Tab
// -----------------------------------------------------------------------------
INT_PTR CALLBACK MainWindow::StartupDlgProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    MainWindow* pThis = nullptr;
    if (message == WM_INITDIALOG) {
        pThis = (MainWindow*)lParam;
        SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)pThis);
        
        HWND hList = GetDlgItem(hWnd, IDC_LIST_STARTUP);
        ListView_SetExtendedListViewStyle(hList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
        ListView_SetImageList(hList, pThis->m_hStartupImageList, LVSIL_SMALL);
        
        LVCOLUMNW lvc = { 0 };
        lvc.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT | LVCF_SUBITEM;
        
        lvc.iSubItem = 0; lvc.pszText = (LPWSTR)L"이름"; lvc.cx = 150; lvc.fmt = LVCFMT_LEFT;
        ListView_InsertColumn(hList, 0, &lvc);
        
        lvc.iSubItem = 1; lvc.pszText = (LPWSTR)L"위치"; lvc.cx = 150; lvc.fmt = LVCFMT_LEFT;
        ListView_InsertColumn(hList, 1, &lvc);
        
        lvc.iSubItem = 2; lvc.pszText = (LPWSTR)L"상태"; lvc.cx = 80; lvc.fmt = LVCFMT_LEFT;
        ListView_InsertColumn(hList, 2, &lvc);
        
        lvc.iSubItem = 3; lvc.pszText = (LPWSTR)L"명령줄"; lvc.cx = 300; lvc.fmt = LVCFMT_LEFT;
        ListView_InsertColumn(hList, 3, &lvc);

        HWND hCombo = GetDlgItem(hWnd, IDC_CMB_STARTUP_FILTER);
        ComboBox_AddString(hCombo, L"전체");
        ComboBox_AddString(hCombo, L"레지스트리");
        ComboBox_AddString(hCombo, L"시작 폴더");
        ComboBox_AddString(hCombo, L"예약 작업");
        ComboBox_AddString(hCombo, L"파일 없음 (유효하지 않음)");
        ComboBox_SetCurSel(hCombo, 0);

        pThis->PopulateStartupList(hList);
        ClearMaxTheme::Apply(hWnd);
    } else {
        pThis = (MainWindow*)GetWindowLongPtr(hWnd, GWLP_USERDATA);
    }

    if (pThis) return pThis->HandleStartupMessage(hWnd, message, wParam, lParam);
    return (INT_PTR)FALSE;
}

INT_PTR MainWindow::HandleStartupMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    { INT_PTR themeResult = 0; if (ClearMaxTheme::HandleMessage(hWnd, message, wParam, lParam, themeResult)) return themeResult; }
    if (message == WM_SIZE) {
        if (wParam != SIZE_MINIMIZED) {
            RECT rcClient; GetClientRect(hWnd, &rcClient);
            int w = rcClient.right, h = rcClient.bottom;
            
            RECT rDLU = { 10, 30, 0, 0 }; 
            MapDialogRect(hWnd, &rDLU);
            int marginX = rDLU.left;
            int marginY = rDLU.top;
            
            int btnY = h - marginY;
            
            HWND hList = GetDlgItem(hWnd, IDC_LIST_STARTUP);
            if (hList) {
                RECT rcL; GetWindowRect(hList, &rcL); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcL, 2);
                SetWindowPos(hList, NULL, 0, 0, w - rcL.left - marginX, btnY - rcL.top - (marginY/3), SWP_NOMOVE | SWP_NOZORDER);
            }
            
            HWND hBtnRefresh = GetDlgItem(hWnd, IDC_BTN_STARTUP_REFRESH);
            if (hBtnRefresh) {
                RECT rcB; GetWindowRect(hBtnRefresh, &rcB); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcB, 2);
                SetWindowPos(hBtnRefresh, NULL, rcB.left, btnY, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }

            
            int currentX = w - marginX;
            HWND hBtnDelete = GetDlgItem(hWnd, IDC_BTN_STARTUP_DELETE);
            if (hBtnDelete) {
                RECT rcB; GetWindowRect(hBtnDelete, &rcB); int bw = rcB.right - rcB.left;
                currentX -= bw;
                SetWindowPos(hBtnDelete, NULL, currentX, btnY, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }
            
            HWND hBtnDisable = GetDlgItem(hWnd, IDC_BTN_STARTUP_DISABLE);
            if (hBtnDisable) {
                RECT rcB; GetWindowRect(hBtnDisable, &rcB); int bw = rcB.right - rcB.left;
                currentX -= (bw + marginX);
                SetWindowPos(hBtnDisable, NULL, currentX, btnY, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }
            
            HWND hBtnEnable = GetDlgItem(hWnd, IDC_BTN_STARTUP_ENABLE);
            if (hBtnEnable) {
                RECT rcB; GetWindowRect(hBtnEnable, &rcB); int bw = rcB.right - rcB.left;
                currentX -= (bw + marginX);
                SetWindowPos(hBtnEnable, NULL, currentX, btnY, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }
        }
        return (INT_PTR)TRUE;
    } else if (message == WM_STARTUP_CLEANUP_DONE) {
        int cleaned = (int)wParam;
        SetDlgItemTextW(hWnd, IDC_BTN_STARTUP_CLEANUP, L"없는 항목 정리");
        EnableWindow(GetDlgItem(hWnd, IDC_BTN_STARTUP_CLEANUP), TRUE);
        PopulateStartupList(GetDlgItem(hWnd, IDC_LIST_STARTUP));
        std::wstring msg = cleaned > 0
            ? L"유효하지 않은 시작프로그램 " + std::to_wstring(cleaned) + L"개를 정리했습니다."
            : L"정리할 항목이 없습니다.";
        MessageBoxW(hWnd, msg.c_str(), L"알림", MB_OK | MB_ICONINFORMATION);
        return (INT_PTR)TRUE;
    } else if (message == WM_COMMAND) {
        int wmId = LOWORD(wParam);
        HWND hList = GetDlgItem(hWnd, IDC_LIST_STARTUP);
        if (wmId == IDC_BTN_STARTUP_CLEANUP) {
            // 전체 스캔이라 UI가 멈추지 않게 백그라운드에서 실행
            SetDlgItemTextW(hWnd, IDC_BTN_STARTUP_CLEANUP, L"정리 중...");
            EnableWindow(GetDlgItem(hWnd, IDC_BTN_STARTUP_CLEANUP), FALSE);
            std::thread([hWnd]() {
                int cleaned = StartupMgr::cleanInvalidStartupItems();
                PostMessageW(hWnd, WM_STARTUP_CLEANUP_DONE, (WPARAM)cleaned, 0);
            }).detach();
        } else if (wmId == IDC_BTN_STARTUP_REFRESH) {
            PopulateStartupList(hList);
        } else if (wmId == IDC_BTN_STARTUP_ENABLE || wmId == IDC_BTN_STARTUP_DISABLE) {
            int sel = ListView_GetNextItem(hList, -1, LVNI_SELECTED);
            if (sel != -1) {
                LVITEMW lvi = {0};
                lvi.mask = LVIF_PARAM;
                lvi.iItem = sel;
                ListView_GetItem(hList, &lvi);
                int idx = (int)lvi.lParam;
                if (idx >= 0 && idx < m_startupItems.size()) {
                    bool enable = (wmId == IDC_BTN_STARTUP_ENABLE);
                    if (StartupMgr::setStartupItemState(m_startupItems[idx], enable)) {
                        ListView_SetItemText(hList, sel, 1, (LPWSTR)m_startupItems[idx].location.c_str());
                        ListView_SetItemText(hList, sel, 2, (LPWSTR)(enable ? L"사용" : L"사용 안 함"));
                        if (m_startupSortColumn != -1) {
                            ListView_SortItems(hList, ListViewStartupCompareProc, (LPARAM)this);
                        }
                    } else {
                        MessageBoxW(hWnd, L"상태 변경에 실패했습니다. (권한 부족 혹은 파일 사용 중)", L"오류", MB_OK | MB_ICONERROR);
                    }
                }
            }
        } else if (wmId == IDC_BTN_STARTUP_DELETE) {
            int sel = ListView_GetNextItem(hList, -1, LVNI_SELECTED);
            if (sel != -1) {
                if (MessageBoxW(hWnd, L"정말로 이 시작 프로그램을 삭제하시겠습니까?", L"경고", MB_YESNO | MB_ICONWARNING) == IDYES) {
                    LVITEMW lvi = {0};
                    lvi.mask = LVIF_PARAM;
                    lvi.iItem = sel;
                    ListView_GetItem(hList, &lvi);
                    int idx = (int)lvi.lParam;
                    if (idx >= 0 && idx < m_startupItems.size()) {
                        if (StartupMgr::deleteStartupItem(m_startupItems[idx])) {
                            PopulateStartupList(hList);
                        } else {
                            MessageBoxW(hWnd, L"삭제에 실패했습니다.", L"오류", MB_OK | MB_ICONERROR);
                        }
                    }
                }
            }
        } else if (HIWORD(wParam) == CBN_SELCHANGE && wmId == IDC_CMB_STARTUP_FILTER) {
            int filterType = ComboBox_GetCurSel((HWND)lParam);
            FilterStartupList(hList, filterType);
        }
    } else if (message == WM_NOTIFY) {
        LPNMHDR lpnmh = (LPNMHDR)lParam;
        if (lpnmh->idFrom == IDC_LIST_STARTUP) {
            if (lpnmh->code == LVN_COLUMNCLICK) {
                LPNMLISTVIEW pnmv = (LPNMLISTVIEW)lParam;
                if (m_startupSortColumn == pnmv->iSubItem) {
                    m_startupSortAscending = !m_startupSortAscending;
                } else {
                    m_startupSortColumn = pnmv->iSubItem;
                    m_startupSortAscending = true;
                }
                HWND hList = GetDlgItem(hWnd, IDC_LIST_STARTUP);
                ListView_SortItems(hList, ListViewStartupCompareProc, (LPARAM)this);
            } else if (lpnmh->code == NM_RCLICK) {
                POINT pt;
                GetCursorPos(&pt);
                ShowStartupContextMenu(hWnd, pt);
            }
        }
    }
    return (INT_PTR)FALSE;
}

static std::wstring ExtractStartupTarget(const StartupItem& item) {
    if (item.isFolderShortcut) {
        std::wstring target = StartupMgr::resolveShortcutTarget(item.shortcutPath);
        if (!target.empty()) {
            std::error_code ec;
            if (fs::exists(target, ec)) {
                return target;
            }
        }
        return item.shortcutPath;
    }

    if (item.command.empty()) return L"";

    std::wstring cmd = TrimSpacesAndQuotes(ExpandEnv(item.command));
    if (cmd.empty()) return L"";

    std::wstring cmdLower = cmd;
    std::transform(cmdLower.begin(), cmdLower.end(), cmdLower.begin(), ::towlower);

    // rundll32.exe 처리
    if (cmdLower.rfind(L"rundll32", 0) == 0) {
        size_t firstSpace = cmd.find(L' ');
        if (firstSpace != std::wstring::npos) {
            std::wstring args = cmd.substr(firstSpace + 1);
            while (!args.empty() && iswspace(args.front())) args.erase(args.begin());

            std::wstring dllPath = L"";
            if (!args.empty() && args.front() == L'\"') {
                size_t closeQ = args.find(L'\"', 1);
                if (closeQ != std::wstring::npos) {
                    dllPath = args.substr(1, closeQ - 1);
                }
            } else {
                size_t comma = args.find(L',');
                size_t space = args.find(L' ');
                size_t endPos = (comma != std::wstring::npos) ? comma : space;
                dllPath = (endPos != std::wstring::npos) ? args.substr(0, endPos) : args;
            }

            if (!dllPath.empty()) {
                dllPath = TrimSpacesAndQuotes(ExpandEnv(dllPath));
                std::error_code ec;
                if (fs::exists(dllPath, ec)) return dllPath;

                wchar_t found[MAX_PATH] = { 0 };
                if (SearchPathW(NULL, dllPath.c_str(), L".dll", MAX_PATH, found, NULL) > 0) {
                    return found;
                }
            }
        }
    }

    // 따옴표로 감싸진 경우
    if (cmd.front() == L'\"') {
        size_t closeQ = cmd.find(L'\"', 1);
        if (closeQ != std::wstring::npos) {
            std::wstring path = cmd.substr(1, closeQ - 1);
            return ExpandEnv(path);
        }
    }

    // 따옴표 없는 경우: 공백 단위로 토큰을 결합하며 실제 파일 존재 여부 확인
    std::wstring candidate = L"";
    std::wistringstream iss(cmd);
    std::wstring token;
    while (iss >> token) {
        if (!candidate.empty()) candidate += L" ";
        candidate += token;

        std::error_code ec;
        if (fs::exists(candidate, ec) && !fs::is_directory(candidate, ec)) {
            return candidate;
        }
    }

    // 대소문자 무관 .exe 확장자 위치 검사
    size_t exePos = cmdLower.find(L".exe");
    if (exePos != std::wstring::npos) {
        std::wstring path = cmd.substr(0, exePos + 4);
        std::error_code ec;
        if (fs::exists(path, ec)) return path;
    }

    // 첫 번째 토큰 SearchPathW 탐색
    size_t firstSpace = cmd.find(L' ');
    std::wstring firstToken = (firstSpace != std::wstring::npos) ? cmd.substr(0, firstSpace) : cmd;
    wchar_t found[MAX_PATH] = { 0 };
    if (SearchPathW(NULL, firstToken.c_str(), L".exe", MAX_PATH, found, NULL) > 0) {
        return found;
    }

    return firstToken;
}

void MainWindow::PopulateStartupList(HWND hList) {
    if (!m_hStartupImageList) return;

    if (ImageList_GetImageCount(m_hStartupImageList) == 0) {
        HICON hDefaultIcon = LoadIconW(NULL, IDI_APPLICATION);
        ImageList_AddIcon(m_hStartupImageList, hDefaultIcon);
    }
    const int defaultIconIdx = 0;

    m_startupItems = StartupMgr::getStartupItems();

    for (auto& item : m_startupItems) {
        std::wstring key = item.location + L"|" + item.name + L"|" + item.command;
        auto it = m_startupCache.find(key);
        if (it != m_startupCache.end() && it->second >= 0) {
            item.iconIndex = it->second;
            continue; // 캐시 적중: 디스크 추출 생략 (0.0001ms)
        }

        std::wstring targetPath = ExtractStartupTarget(item);
        HICON hIcon = NULL;
        if (!targetPath.empty()) {
            hIcon = ExtractIconFromSpec(targetPath);
        }

        if (hIcon != NULL) {
            item.iconIndex = ImageList_AddIcon(m_hStartupImageList, hIcon);
            DestroyIcon(hIcon);
        } else {
            item.iconIndex = defaultIconIdx;
        }

        m_startupCache[key] = item.iconIndex;
    }

    HWND hCombo = GetDlgItem(GetParent(hList), IDC_CMB_STARTUP_FILTER);
    int filterType = ComboBox_GetCurSel(hCombo);
    if (filterType == CB_ERR) filterType = 0;
    
    FilterStartupList(hList, filterType);
}

void MainWindow::FilterStartupList(HWND hList, int filterType) {
    SendMessageW(hList, WM_SETREDRAW, FALSE, 0);

    int topIndex = ListView_GetTopIndex(hList);
    int selItem = ListView_GetNextItem(hList, -1, LVNI_SELECTED);
    std::wstring selName;
    if (selItem != -1) {
        wchar_t buf[256] = {0};
        ListView_GetItemText(hList, selItem, 0, buf, 256);
        selName = buf;
    }

    ListView_DeleteAllItems(hList);

    for (size_t i = 0; i < m_startupItems.size(); ++i) {
        const auto& item = m_startupItems[i];
        
        if (filterType == 1 && (item.isFolderShortcut || item.isScheduledTask)) continue;
        if (filterType == 2 && !item.isFolderShortcut) continue;
        if (filterType == 3 && !item.isScheduledTask) continue;
        if (filterType == 4 && !item.isFileMissing) continue;

        LVITEMW lvi = { 0 };
        lvi.mask = LVIF_TEXT | LVIF_PARAM | LVIF_IMAGE;
        lvi.iItem = ListView_GetItemCount(hList);
        lvi.iSubItem = 0;
        lvi.pszText = (LPWSTR)item.name.c_str();
        lvi.lParam = (LPARAM)i;
        lvi.iImage = item.iconIndex;
        
        int row = ListView_InsertItem(hList, &lvi);
        if (row != -1) {
            ListView_SetItemText(hList, row, 1, (LPWSTR)item.location.c_str());

            std::wstring statusStr = item.isEnabled ? L"사용" : L"사용 안 함";
            if (item.isFileMissing) {
                statusStr += L" (파일 없음)";
            }
            ListView_SetItemText(hList, row, 2, (LPWSTR)statusStr.c_str());
            ListView_SetItemText(hList, row, 3, (LPWSTR)item.command.c_str());
        }
    }

    if (m_startupSortColumn != -1) {
        ListView_SortItems(hList, ListViewStartupCompareProc, (LPARAM)this);
    }

    if (!selName.empty()) {
        int count = ListView_GetItemCount(hList);
        for (int i = 0; i < count; ++i) {
            wchar_t buf[256] = {0};
            ListView_GetItemText(hList, i, 0, buf, 256);
            if (selName == buf) {
                ListView_SetItemState(hList, i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                break;
            }
        }
    }

    if (topIndex > 0) {
        int perPage = ListView_GetCountPerPage(hList);
        int targetBottom = topIndex + perPage - 1;
        int count = ListView_GetItemCount(hList);
        if (targetBottom >= count) targetBottom = count - 1;
        if (targetBottom >= 0) {
            ListView_EnsureVisible(hList, targetBottom, FALSE);
            ListView_EnsureVisible(hList, topIndex, FALSE);
        }
    }

    SendMessageW(hList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hList, NULL, FALSE);
}

int CALLBACK MainWindow::ListViewStartupCompareProc(LPARAM lParam1, LPARAM lParam2, LPARAM lParamSort) {
    MainWindow* pThis = (MainWindow*)lParamSort;
    const StartupItem& item1 = pThis->m_startupItems[lParam1];
    const StartupItem& item2 = pThis->m_startupItems[lParam2];
    
    int result = 0;
    switch (pThis->m_startupSortColumn) {
        case 0: result = _wcsicmp(item1.name.c_str(), item2.name.c_str()); break;
        case 1: result = _wcsicmp(item1.location.c_str(), item2.location.c_str()); break;
        case 2: result = (item1.isEnabled == item2.isEnabled) ? 0 : (item1.isEnabled ? 1 : -1); break;
        case 3: result = _wcsicmp(item1.command.c_str(), item2.command.c_str()); break;
    }
    return pThis->m_startupSortAscending ? result : -result;
}

void MainWindow::ShowStartupContextMenu(HWND hWnd, POINT pt) {
    HMENU hMenu = CreatePopupMenu();
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, IDC_BTN_STARTUP_ENABLE, L"활성화");
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, IDC_BTN_STARTUP_DISABLE, L"비활성화");
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, IDC_BTN_STARTUP_DELETE, L"삭제");
    
    TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hWnd, NULL);
    DestroyMenu(hMenu);
}

static std::wstring FormatSizeStr(uint64_t bytes) {
    const wchar_t* sizes[] = { L"B", L"KB", L"MB", L"GB", L"TB" };
    int i = 0;
    double dblByte = static_cast<double>(bytes);
    while (dblByte >= 1024 && i < 4) {
        dblByte /= 1024;
        i++;
    }
    wchar_t buf[64];
    if (i == 0) swprintf_s(buf, L"%I64u B", bytes);
    else swprintf_s(buf, L"%.1f %s", dblByte, sizes[i]);
    return buf;
}

INT_PTR CALLBACK MainWindow::AnalyzerDlgProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    MainWindow* pThis = nullptr;
    if (message == WM_INITDIALOG) {
        pThis = (MainWindow*)lParam;
        SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)pThis);
    } else {
        pThis = (MainWindow*)GetWindowLongPtr(hWnd, GWLP_USERDATA);
    }

    if (pThis) {
        return pThis->HandleAnalyzerMessage(hWnd, message, wParam, lParam);
    }
    return (INT_PTR)FALSE;
}

INT_PTR MainWindow::HandleAnalyzerMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    { INT_PTR themeResult = 0; if (ClearMaxTheme::HandleMessage(hWnd, message, wParam, lParam, themeResult)) return themeResult; }
    switch (message) {
        case WM_INITDIALOG: {
            HWND hCombo = GetDlgItem(hWnd, IDC_CMB_ANALYZER_DRIVE);
            PopulateDrivesCombo(hCombo, false);

            // Set up TreeView with system image list and double buffering
            HWND hTree = GetDlgItem(hWnd, IDC_TREE_ANALYZER);
            TreeView_SetExtendedStyle(hTree, TVS_EX_DOUBLEBUFFER, TVS_EX_DOUBLEBUFFER);
            SHFILEINFOW sfi = {0};
            HIMAGELIST hImageList = (HIMAGELIST)SHGetFileInfoW(L"C:\\", 0, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX | SHGFI_SMALLICON);
            TreeView_SetImageList(hTree, hImageList, TVSIL_NORMAL);
            
            HWND hSortCombo = GetDlgItem(hWnd, IDC_CMB_ANALYZER_SORT);
            SendMessageW(hSortCombo, CB_ADDSTRING, 0, (LPARAM)L"용량순");
            SendMessageW(hSortCombo, CB_ADDSTRING, 0, (LPARAM)L"이름순");
            SendMessageW(hSortCombo, CB_SETCURSEL, 0, 0);
            ClearMaxTheme::Apply(hWnd);
            
            return (INT_PTR)TRUE;
        }

        case WM_COMMAND: {
            int wmId = LOWORD(wParam);
            if (wmId == IDC_BTN_ANALYZER_SCAN && m_analyzerScanning) {
                // 스캔 중에는 같은 버튼이 중지 버튼
                m_cancelAnalyzer = true;
                SetDlgItemTextW(hWnd, IDC_BTN_ANALYZER_SCAN, L"중지 중...");
                EnableWindow(GetDlgItem(hWnd, IDC_BTN_ANALYZER_SCAN), FALSE);
                return (INT_PTR)TRUE;
            }
            if (wmId == IDC_BTN_ANALYZER_SCAN) {
                HWND hCombo = GetDlgItem(hWnd, IDC_CMB_ANALYZER_DRIVE);
                int sel = SendMessageW(hCombo, CB_GETCURSEL, 0, 0);
                if (sel != CB_ERR) {
                    wchar_t buf[256];
                    SendMessageW(hCombo, CB_GETLBTEXT, sel, (LPARAM)buf);
                    std::wstring rawDrive(buf);
                    std::wstring driveKey = ExtractDrivePath(rawDrive);

                    bool isMtp = IsMtpDevice(driveKey) || IsMtpDevice(rawDrive);

                    m_analyzerScanning = true;
                    SetDlgItemTextW(hWnd, IDC_BTN_ANALYZER_SCAN, L"중지");
                    EnableWindow(GetDlgItem(hWnd, IDC_BTN_ANALYZER_SCAN), TRUE);
                    EnableWindow(GetDlgItem(hWnd, IDC_CMB_ANALYZER_DRIVE), FALSE);
                    
                    m_cancelAnalyzer = false;
                    HWND hTree = GetDlgItem(hWnd, IDC_TREE_ANALYZER);
                    TreeView_DeleteAllItems(hTree);
                    
                    m_spaceAnalyzer = std::make_unique<SpaceAnalyzer>();

                    if (isMtp) {
                        std::wstring deviceId = GetMtpDeviceId(rawDrive);
                        std::wstring deviceName = rawDrive;

                        SetDlgItemTextW(hWnd, IDC_LBL_ANALYZER_PATH, L"스마트폰 연결 및 스캔 시작 중...");

                        std::thread([this, hWnd, deviceId, deviceName]() {
                            m_spaceAnalyzer->scanMtpDevice(deviceId, deviceName, [this, hWnd](int fileCount, const std::wstring& currentItem) {
                                wchar_t statusBuf[128];
                                swprintf_s(statusBuf, L"스마트폰 스캔 중... (%d개 항목) %s", fileCount, currentItem.c_str());
                                SetDlgItemTextW(hWnd, IDC_LBL_ANALYZER_PATH, statusBuf);
                            }, [this]() -> bool {
                                return m_cancelAnalyzer;
                            });
                            PostMessageW(hWnd, WM_APP + 200, 0, 0);
                        }).detach();
                    } else {
                        std::wstring drive = driveKey;
                        if (drive.empty()) drive = L"C:\\";
                        else if (drive.back() != L'\\') drive += L"\\";

                        uint64_t totalUsedSpace = 0;
                        ULARGE_INTEGER freeBytesAvailable, totalNumberOfBytes, totalNumberOfFreeBytes;
                        if (GetDiskFreeSpaceExW(drive.c_str(), &freeBytesAvailable, &totalNumberOfBytes, &totalNumberOfFreeBytes)) {
                            totalUsedSpace = totalNumberOfBytes.QuadPart - totalNumberOfFreeBytes.QuadPart;
                        }

                        std::thread([this, hWnd, drive, totalUsedSpace]() {
                            m_spaceAnalyzer->scanPath(drive, [this, hWnd, totalUsedSpace](int p, const std::wstring& path) {
                                if (totalUsedSpace > 0 && m_spaceAnalyzer->getRoot()) {
                                    uint64_t currentSize = m_spaceAnalyzer->getRoot()->size;
                                    double pct = (double)currentSize / totalUsedSpace * 100.0;
                                    if (pct > 100.0) pct = 100.0;
                                    wchar_t buf[64];
                                    swprintf(buf, 64, L"스캔 진행율: %.1f%%", pct);
                                    SetDlgItemTextW(hWnd, IDC_LBL_ANALYZER_PATH, buf);
                                } else {
                                    SetDlgItemTextW(hWnd, IDC_LBL_ANALYZER_PATH, L"스캔 진행 중...");
                                }
                            }, [this]() -> bool {
                                return m_cancelAnalyzer;
                            });
                            PostMessageW(hWnd, WM_APP + 200, 0, 0);
                        }).detach();
                    }

                    // Add root node instantly
                    Sleep(50);
                    DirNode* root = m_spaceAnalyzer->getRoot();
                    if (root) {
                        SHFILEINFOW sfi = {0};
                        if (isMtp) {
                            SHGetFileInfoW(L"C:\\", FILE_ATTRIBUTE_DIRECTORY, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
                        } else {
                            std::wstring drive = driveKey;
                            if (drive.empty()) drive = L"C:\\";
                            else if (drive.back() != L'\\') drive += L"\\";
                            SHGetFileInfoW(drive.c_str(), FILE_ATTRIBUTE_DIRECTORY, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
                        }

                        TVINSERTSTRUCTW tvis = {0};
                        tvis.hParent = TVI_ROOT;
                        tvis.hInsertAfter = TVI_LAST;
                        tvis.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM | TVIF_CHILDREN;
                        std::wstring rootText = L"               " + root->name;
                        tvis.item.pszText = (LPWSTR)rootText.c_str();
                        tvis.item.iImage = sfi.iIcon;
                        tvis.item.iSelectedImage = sfi.iIcon;
                        tvis.item.cChildren = 1;
                        tvis.item.lParam = (LPARAM)root;

                        HTREEITEM hRoot = TreeView_InsertItem(hTree, &tvis);
                        if (hRoot) {
                            TreeView_Expand(hTree, hRoot, TVE_EXPAND);
                        }
                    }

                    SetTimer(hWnd, 1, 500, NULL); // UI update timer
                }
            } else if (HIWORD(wParam) == CBN_SELCHANGE && wmId == IDC_CMB_ANALYZER_SORT) {
                HWND hSortCombo = GetDlgItem(hWnd, IDC_CMB_ANALYZER_SORT);
                int sel = SendMessageW(hSortCombo, CB_GETCURSEL, 0, 0);
                if (sel == 0) m_analyzerSortMode = SpaceAnalyzer::SortMode::SizeDesc;
                else m_analyzerSortMode = SpaceAnalyzer::SortMode::NameAsc;
                
                // Reload tree from root to apply new sort
                if (m_spaceAnalyzer && m_spaceAnalyzer->getRoot()) {
                    HWND hTree = GetDlgItem(hWnd, IDC_TREE_ANALYZER);
                    TreeView_DeleteAllItems(hTree);
                    DirNode* root = m_spaceAnalyzer->getRoot();
                    
                    std::wstring drive = root->name; // not exact path, but okay for root
                    HWND hCombo = GetDlgItem(hWnd, IDC_CMB_ANALYZER_DRIVE);
                    int driveSel = SendMessageW(hCombo, CB_GETCURSEL, 0, 0);
                    if (driveSel != CB_ERR) {
                        wchar_t buf[256];
                        SendMessageW(hCombo, CB_GETLBTEXT, driveSel, (LPARAM)buf);
                        drive = ExtractDrivePath(buf);
                        if (!drive.empty() && !IsMtpDevice(drive) && drive.back() != L'\\') drive += L"\\";
                    }
                    
                    SHFILEINFOW sfi = {0};
                    if (IsMtpDevice(drive) || IsMtpDevice(root->name)) {
                        SHGetFileInfoW(L"C:\\", FILE_ATTRIBUTE_DIRECTORY, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
                    } else {
                        SHGetFileInfoW(drive.c_str(), FILE_ATTRIBUTE_DIRECTORY, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
                    }
                    
                    TVINSERTSTRUCTW tvis = {0};
                    tvis.hParent = TVI_ROOT;
                    tvis.hInsertAfter = TVI_LAST;
                    tvis.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM | TVIF_CHILDREN;
                    std::wstring rootText = L"               " + root->name;
                    tvis.item.pszText = (LPWSTR)rootText.c_str();
                    tvis.item.iImage = sfi.iIcon;
                    tvis.item.iSelectedImage = sfi.iIcon;
                    tvis.item.cChildren = 1;
                    tvis.item.lParam = (LPARAM)root;
                    
                    HTREEITEM hRoot = TreeView_InsertItem(hTree, &tvis);
                    if (hRoot) {
                        UpdateTreeViewNode(hTree, hRoot);
                        TreeView_Expand(hTree, hRoot, TVE_EXPAND);
                    }
                }
            }
            return (INT_PTR)TRUE;
        }
        
        case WM_TIMER: {
            if (wParam == 1) {
                HWND hTree = GetDlgItem(hWnd, IDC_TREE_ANALYZER);
                HTREEITEM hRoot = TreeView_GetRoot(hTree);
                if (!hRoot && m_spaceAnalyzer && m_spaceAnalyzer->getRoot()) {
                    DirNode* root = m_spaceAnalyzer->getRoot();
                    SHFILEINFOW sfi = {0};
                    SHGetFileInfoW(L"C:\\", FILE_ATTRIBUTE_DIRECTORY, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);

                    TVINSERTSTRUCTW tvis = {0};
                    tvis.hParent = TVI_ROOT;
                    tvis.hInsertAfter = TVI_LAST;
                    tvis.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM | TVIF_CHILDREN;
                    std::wstring rootText = L"               " + root->name;
                    tvis.item.pszText = (LPWSTR)rootText.c_str();
                    tvis.item.iImage = sfi.iIcon;
                    tvis.item.iSelectedImage = sfi.iIcon;
                    tvis.item.cChildren = 1;
                    tvis.item.lParam = (LPARAM)root;

                    hRoot = TreeView_InsertItem(hTree, &tvis);
                }
                if (hRoot) {
                    if (!(TreeView_GetItemState(hTree, hRoot, TVIS_EXPANDED) & TVIS_EXPANDED)) {
                        TreeView_Expand(hTree, hRoot, TVE_EXPAND);
                    }
                    
                    UpdateTreeViewNode(hTree, hRoot);
                    // Force redraw for custom draw background
                    InvalidateRect(hTree, NULL, FALSE);
                }
            }
            return (INT_PTR)TRUE;
        }

        case WM_SIZE: {
            if (wParam != SIZE_MINIMIZED) {
                RECT rcClient; GetClientRect(hWnd, &rcClient);
                int w = rcClient.right, h = rcClient.bottom;

                RECT rDLU = { 10, 10, 10, 10 }; MapDialogRect(hWnd, &rDLU);
                int m10 = rDLU.left;

                HWND hTree = GetDlgItem(hWnd, IDC_TREE_ANALYZER);
                HWND hProg = GetDlgItem(hWnd, IDC_PROG_ANALYZER);

                if (hProg) {
                    RECT rcP; GetWindowRect(hProg, &rcP); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcP, 2);
                    int progH = rcP.bottom - rcP.top;
                    int progY = h - m10 - progH;
                    SetWindowPos(hProg, NULL, rcP.left, progY, w - rcP.left - m10, progH, SWP_NOZORDER);
                }

                if (hTree) {
                    RECT rcT; GetWindowRect(hTree, &rcT); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcT, 2);
                    RECT rcP; GetWindowRect(hProg, &rcP); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcP, 2);
                    int treeH = rcP.top - m10 - rcT.top;
                    if (treeH < 50) treeH = 50;
                    SetWindowPos(hTree, NULL, 0, 0, w - rcT.left - m10, treeH, SWP_NOMOVE | SWP_NOZORDER);
                }

                HWND hLbl = GetDlgItem(hWnd, IDC_LBL_ANALYZER_PATH);
                if (hLbl) {
                    RECT rcL; GetWindowRect(hLbl, &rcL); MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcL, 2);
                    SetWindowPos(hLbl, NULL, 0, 0, w - rcL.left - m10, rcL.bottom - rcL.top, SWP_NOMOVE | SWP_NOZORDER);
                }
            }
            return (INT_PTR)TRUE;
        }


        case WM_APP_ANALYZE_PATH: {
            std::wstring* pPath = (std::wstring*)lParam;
            if (pPath) {
                std::wstring analyzePath = *pPath;
                delete pPath;

                // Select drive combo if possible, otherwise just use the path
                std::wstring driveRoot = analyzePath.substr(0, 2);
                HWND hCombo = GetDlgItem(hWnd, IDC_CMB_ANALYZER_DRIVE);
                int count = SendMessageW(hCombo, CB_GETCOUNT, 0, 0);
                for (int i = 0; i < count; ++i) {
                    wchar_t buf[256];
                    SendMessageW(hCombo, CB_GETLBTEXT, i, (LPARAM)buf);
                    std::wstring candidate = ExtractDrivePath(buf);
                    if (_wcsnicmp(candidate.c_str(), driveRoot.c_str(), 2) == 0) {
                        SendMessageW(hCombo, CB_SETCURSEL, i, 0);
                        break;
                    }
                }

                m_analyzerScanning = true;
                SetDlgItemTextW(hWnd, IDC_BTN_ANALYZER_SCAN, L"중지");
                EnableWindow(GetDlgItem(hWnd, IDC_BTN_ANALYZER_SCAN), TRUE);
                EnableWindow(GetDlgItem(hWnd, IDC_CMB_ANALYZER_DRIVE), FALSE);
                
                m_cancelAnalyzer = false;
                HWND hTree = GetDlgItem(hWnd, IDC_TREE_ANALYZER);
                TreeView_DeleteAllItems(hTree);
                
                m_spaceAnalyzer = std::make_unique<SpaceAnalyzer>();
                
                uint64_t totalUsedSpace = 0;
                ULARGE_INTEGER freeBytesAvailable, totalNumberOfBytes, totalNumberOfFreeBytes;
                if (GetDiskFreeSpaceExW(analyzePath.c_str(), &freeBytesAvailable, &totalNumberOfBytes, &totalNumberOfFreeBytes)) {
                    totalUsedSpace = totalNumberOfBytes.QuadPart - totalNumberOfFreeBytes.QuadPart;
                }
                
                std::thread([this, hWnd, analyzePath, totalUsedSpace]() {
                    m_spaceAnalyzer->scanPath(analyzePath, [this, hWnd, totalUsedSpace](int p, const std::wstring& path) {
                        if (totalUsedSpace > 0 && m_spaceAnalyzer->getRoot()) {
                            uint64_t currentSize = m_spaceAnalyzer->getRoot()->size;
                            double pct = (double)currentSize / totalUsedSpace * 100.0;
                            if (pct > 100.0) pct = 100.0;
                            wchar_t buf[64];
                            swprintf(buf, 64, L"스캔 진행율: %.1f%%", pct);
                            SetDlgItemTextW(hWnd, IDC_LBL_ANALYZER_PATH, buf);
                        } else {
                            SetDlgItemTextW(hWnd, IDC_LBL_ANALYZER_PATH, L"스캔 진행 중...");
                        }
                    }, [this]() -> bool {
                        return m_cancelAnalyzer;
                    });
                    PostMessageW(hWnd, WM_APP + 200, 0, 0);
                }).detach();
                
                Sleep(50);
                DirNode* root = m_spaceAnalyzer->getRoot();
                if (root) {
                    SHFILEINFOW sfi = {0};
                    SHGetFileInfoW(analyzePath.c_str(), FILE_ATTRIBUTE_DIRECTORY, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
                    
                    TVINSERTSTRUCTW tvis = {0};
                    tvis.hParent = TVI_ROOT;
                    tvis.hInsertAfter = TVI_LAST;
                    tvis.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM | TVIF_CHILDREN;
                    tvis.item.pszText = (LPWSTR)analyzePath.c_str();
                    tvis.item.iImage = sfi.iIcon;
                    tvis.item.iSelectedImage = sfi.iIcon;
                    tvis.item.cChildren = 1;
                    tvis.item.lParam = (LPARAM)root;
                    
                    HTREEITEM hRoot = TreeView_InsertItem(hTree, &tvis);
                    TreeView_Expand(hTree, hRoot, TVE_EXPAND);
                }
                SetTimer(hWnd, 1, 500, NULL);
            }
            return (INT_PTR)TRUE;
        }

        case WM_APP + 200: {
            // Scan complete
            KillTimer(hWnd, 1);
            HWND hTree = GetDlgItem(hWnd, IDC_TREE_ANALYZER);
            HTREEITEM hRoot = TreeView_GetRoot(hTree);
            if (!hRoot && m_spaceAnalyzer && m_spaceAnalyzer->getRoot()) {
                DirNode* root = m_spaceAnalyzer->getRoot();
                SHFILEINFOW sfi = {0};
                SHGetFileInfoW(L"C:\\", FILE_ATTRIBUTE_DIRECTORY, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);

                TVINSERTSTRUCTW tvis = {0};
                tvis.hParent = TVI_ROOT;
                tvis.hInsertAfter = TVI_LAST;
                tvis.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM | TVIF_CHILDREN;
                std::wstring rootText = L"               " + root->name;
                tvis.item.pszText = (LPWSTR)rootText.c_str();
                tvis.item.iImage = sfi.iIcon;
                tvis.item.iSelectedImage = sfi.iIcon;
                tvis.item.cChildren = 1;
                tvis.item.lParam = (LPARAM)root;

                hRoot = TreeView_InsertItem(hTree, &tvis);
            }
            if (hRoot) {
                UpdateTreeViewNode(hTree, hRoot);
                TreeView_Expand(hTree, hRoot, TVE_EXPAND);
                InvalidateRect(hTree, NULL, FALSE);
            }
            SetDlgItemTextW(hWnd, IDC_LBL_ANALYZER_PATH, m_cancelAnalyzer ? L"스캔 중지됨" : L"스캔 완료");
            m_analyzerScanning = false;
            SetDlgItemTextW(hWnd, IDC_BTN_ANALYZER_SCAN, L"스캔");
            EnableWindow(GetDlgItem(hWnd, IDC_BTN_ANALYZER_SCAN), TRUE);
            EnableWindow(GetDlgItem(hWnd, IDC_CMB_ANALYZER_DRIVE), TRUE);
            return (INT_PTR)TRUE;
        }

        case WM_APP + 201: {
            HWND hTree = (HWND)wParam;
            int scrollPos = (int)lParam;
            SendMessage(hTree, WM_VSCROLL, MAKEWPARAM(SB_THUMBPOSITION, scrollPos), 0);
            return (INT_PTR)TRUE;
        }

        case WM_NOTIFY: {
            LPNMHDR lpnm = (LPNMHDR)lParam;
            if (lpnm->idFrom == IDC_TREE_ANALYZER) {
                if (lpnm->code == TVN_ITEMEXPANDINGW) {
                    LPNMTREEVIEWW pnmtv = (LPNMTREEVIEWW)lParam;
                    if (pnmtv->action == TVE_EXPAND) {
                        HWND hTree = GetDlgItem(hWnd, IDC_TREE_ANALYZER);
                        
                        // Prevent jumping by saving and restoring scroll pos
                        int scrollPos = GetScrollPos(hTree, SB_VERT);
                        SendMessage(hTree, WM_SETREDRAW, FALSE, 0);

                        HTREEITEM hChild = TreeView_GetChild(hTree, pnmtv->itemNew.hItem);
                        if (!hChild) {
                            DirNode* node = (DirNode*)pnmtv->itemNew.lParam;
                            if (node && m_spaceAnalyzer) {
                                auto children = m_spaceAnalyzer->getSortedChildren(node, m_analyzerSortMode);
                                for (auto* child : children) {
                                    SHFILEINFOW sfi = {0};
                                    DWORD attr = child->isDir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
                                    std::wstring dummyPath = child->isDir ? L"dummy.folder" : child->name; 
                                    SHGetFileInfoW(dummyPath.c_str(), attr, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
                                    
                                    std::wstring text = L"                    " + child->name;
                                    
                                    TVINSERTSTRUCTW tvis = {0};
                                    tvis.hParent = pnmtv->itemNew.hItem;
                                    tvis.hInsertAfter = TVI_LAST;
                                    tvis.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM | TVIF_CHILDREN;
                                    tvis.item.pszText = (LPWSTR)text.c_str();
                                    tvis.item.iImage = sfi.iIcon;
                                    tvis.item.iSelectedImage = sfi.iIcon;
                                    tvis.item.cChildren = child->isDir ? 1 : 0;
                                    tvis.item.lParam = (LPARAM)child;
                                    
                                    TreeView_InsertItem(hTree, &tvis);
                                }
                            }
                        }
                        
                        SendMessage(hTree, WM_SETREDRAW, TRUE, 0);
                        PostMessage(hWnd, WM_APP + 201, (WPARAM)hTree, (LPARAM)scrollPos);
                    }
                } else if (lpnm->code == NM_CUSTOMDRAW) {
                    LPNMTVCUSTOMDRAW pcd = (LPNMTVCUSTOMDRAW)lParam;
                    switch (pcd->nmcd.dwDrawStage) {
                        case CDDS_PREPAINT:
                            SetWindowLongPtr(hWnd, DWLP_MSGRESULT, CDRF_NOTIFYITEMDRAW);
                            return (INT_PTR)TRUE;
                        case CDDS_ITEMPREPAINT:
                            SetWindowLongPtr(hWnd, DWLP_MSGRESULT, CDRF_NOTIFYPOSTPAINT);
                            return (INT_PTR)TRUE;
                        case CDDS_ITEMPOSTPAINT: {
                            DirNode* node = (DirNode*)pcd->nmcd.lItemlParam;
                            if (node && m_spaceAnalyzer && m_spaceAnalyzer->getRoot()) {
                                HWND hTree = pcd->nmcd.hdr.hwndFrom;
                                HDC hdc = pcd->nmcd.hdc;
                                RECT rcItem;
                                TreeView_GetItemRect(hTree, (HTREEITEM)pcd->nmcd.dwItemSpec, &rcItem, TRUE); 
                                RECT rcClient; GetClientRect(hTree, &rcClient);
                                
                                bool isSelected = (pcd->nmcd.uItemState & CDIS_SELECTED) != 0;
                                
                                HBRUSH hBg = CreateSolidBrush(isSelected ? GetSysColor(COLOR_HIGHLIGHT) : GetSysColor(COLOR_WINDOW));
                                FillRect(hdc, &rcItem, hBg);
                                DeleteObject(hBg);
                                
                                uint64_t totalSize = m_spaceAnalyzer->getRoot()->size;
                                if (totalSize > 0 && node->size > 0 && !isSelected) {
                                    double pct = (double)node->size / totalSize;
                                    RECT rcBar = rcItem;
                                    rcBar.right = rcItem.left + (LONG)((rcClient.right - rcItem.left) * pct);
                                    HBRUSH hBrush = CreateSolidBrush(RGB(255, 235, 155));
                                    FillRect(hdc, &rcBar, hBrush);
                                    DeleteObject(hBrush);
                                }
                                
                                SetBkMode(hdc, TRANSPARENT);
                                SetTextColor(hdc, isSelected ? GetSysColor(COLOR_HIGHLIGHTTEXT) : GetSysColor(COLOR_WINDOWTEXT));
                                
                                std::wstring sizeStr = FormatSizeStr(node->size);
                                RECT rcSize = rcItem;
                                rcSize.right = rcItem.left + 75; 
                                DrawTextW(hdc, sizeStr.c_str(), -1, &rcSize, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                                
                                RECT rcName = rcItem;
                                rcName.left = rcSize.right + 10;
                                rcName.right = rcClient.right;
                                DrawTextW(hdc, node->name.c_str(), -1, &rcName, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                            }
                            SetWindowLongPtr(hWnd, DWLP_MSGRESULT, CDRF_DODEFAULT);
                            return (INT_PTR)TRUE;
                        }
                    }
                } else if (lpnm->code == NM_RCLICK) {
                    DWORD pos = GetMessagePos();
                    POINT pt = { GET_X_LPARAM(pos), GET_Y_LPARAM(pos) };
                    HWND hTree = GetDlgItem(hWnd, IDC_TREE_ANALYZER);
                    
                    POINT ptClient = pt;
                    ScreenToClient(hTree, &ptClient);
                    TVHITTESTINFO ht = {0};
                    ht.pt = ptClient;
                    HTREEITEM hItem = TreeView_HitTest(hTree, &ht);
                    
                    if (hItem) {
                        TreeView_SelectItem(hTree, hItem);
                        TVITEMW tvi = {0};
                        tvi.mask = TVIF_PARAM;
                        tvi.hItem = hItem;
                        if (TreeView_GetItem(hTree, &tvi)) {
                            DirNode* node = (DirNode*)tvi.lParam;
                            if (node) {
                                std::wstring fullPath;
                                DirNode* temp = node;
                                while(temp) {
                                    if (fullPath.empty()) fullPath = temp->name;
                                    else {
                                        if (temp->name.back() == L'\\') fullPath = temp->name + fullPath;
                                        else fullPath = temp->name + L"\\" + fullPath;
                                    }
                                    temp = temp->parent;
                                }
                                // 탐색기 셸 메뉴는 확장 프로그램들을 전부 로딩해
                                // 스캔 중 심하게 버벅이므로 전용 메뉴만 사용
                                bool pathExists = GetFileAttributesW(fullPath.c_str()) != INVALID_FILE_ATTRIBUTES;
                                HMENU hMenu = CreatePopupMenu();
                                AppendMenuW(hMenu, MF_STRING | (pathExists ? 0 : MF_GRAYED), 1,
                                            node->isDir ? L"폴더 열기" : L"파일 위치 열기");
                                AppendMenuW(hMenu, MF_STRING | ((pathExists && node->parent) ? 0 : MF_GRAYED), 2, L"삭제");
                                int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN, pt.x, pt.y, 0, hWnd, nullptr);
                                DestroyMenu(hMenu);

                                if (cmd == 1) {
                                    if (node->isDir) {
                                        ShellExecuteW(NULL, L"explore", fullPath.c_str(), NULL, NULL, SW_SHOWNORMAL);
                                    } else {
                                        std::wstring args = L"/select,\"" + fullPath + L"\"";
                                        ShellExecuteW(NULL, L"open", L"explorer.exe", args.c_str(), NULL, SW_SHOWNORMAL);
                                    }
                                } else if (cmd == 2) {
                                    std::wstring msg = L"'" + node->name + (node->isDir ? L"' 폴더를 휴지통으로 삭제하시겠습니까?" : L"' 파일을 휴지통으로 삭제하시겠습니까?");
                                    if (MessageBoxW(hWnd, msg.c_str(), L"삭제 확인", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                                        std::wstring from = fullPath;
                                        from.push_back(L'\0');
                                        from.push_back(L'\0');
                                        SHFILEOPSTRUCTW op = {0};
                                        op.hwnd = hWnd;
                                        op.wFunc = FO_DELETE;
                                        op.pFrom = from.c_str();
                                        op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI;
                                        int rc = SHFileOperationW(&op);
                                        if (GetFileAttributesW(fullPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
                                            // 스캔 중에는 스캔 스레드가 노드를 참조할 수 있어
                                            // 노드 해제는 하지 않고 트리 항목만 제거
                                            if (!m_analyzerScanning && m_spaceAnalyzer) {
                                                m_spaceAnalyzer->removeNode(node);
                                            }
                                            TreeView_DeleteItem(hTree, hItem);
                                        } else if (rc != 0 || op.fAnyOperationsAborted) {
                                            MessageBoxW(hWnd, L"삭제에 실패했습니다. 사용 중인 파일이 있는지 확인하세요.", L"오류", MB_OK | MB_ICONERROR);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            break;
        }
    }
    return (INT_PTR)FALSE;
}

int CALLBACK TreeViewCompareProc(LPARAM lParam1, LPARAM lParam2, LPARAM lParamSort) {
    DirNode* node1 = (DirNode*)lParam1;
    DirNode* node2 = (DirNode*)lParam2;
    SpaceAnalyzer::SortMode mode = (SpaceAnalyzer::SortMode)lParamSort;
    
    if (node1->isDir != node2->isDir) return node1->isDir ? -1 : 1;
    if (mode == SpaceAnalyzer::SortMode::SizeDesc) {
        if (node1->size == node2->size) return 0;
        return node1->size > node2->size ? -1 : 1;
    } else {
        return _wcsicmp(node1->name.c_str(), node2->name.c_str());
    }
}

void MainWindow::UpdateTreeViewNode(HWND hTree, HTREEITEM hItem) {
    if (!hItem) return;

    // Get current item text
    wchar_t buf[256];
    TVITEMW tvi = {0};
    tvi.mask = TVIF_TEXT | TVIF_PARAM | TVIF_STATE;
    tvi.pszText = buf;
    tvi.cchTextMax = 256;
    tvi.hItem = hItem;
    if (TreeView_GetItem(hTree, &tvi)) {
        DirNode* node = (DirNode*)tvi.lParam;
        if (node) {
            std::wstring newText = L"                    " + node->name;
            if (newText != buf) {
                tvi.pszText = (LPWSTR)newText.c_str();
                tvi.mask = TVIF_TEXT;
                TreeView_SetItem(hTree, &tvi);
            }
        }
        
        // If expanded, update children
        if (tvi.state & TVIS_EXPANDED) {
            HTREEITEM hChild = TreeView_GetChild(hTree, hItem);
            while (hChild) {
                UpdateTreeViewNode(hTree, hChild);
                hChild = TreeView_GetNextSibling(hTree, hChild);
            }
            
            TVSORTCB sortCB;
            sortCB.hParent = hItem;
            sortCB.lpfnCompare = TreeViewCompareProc;
            sortCB.lParam = (LPARAM)m_analyzerSortMode;
            TreeView_SortChildrenCB(hTree, &sortCB, 0);
        }
    }
}

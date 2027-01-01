#include "Style.h"
#include <commctrl.h>
#include <uxtheme.h>
#include <gdiplus.h>
#include <string>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "uxtheme.lib")

namespace {
const wchar_t* kAppliedProp = L"ClearMaxStyleApplied";
const wchar_t* kDefProp = L"ClearMaxStyleDefault";
const wchar_t* kSubclassProp = L"ClearMaxStyleSubclassed";
const wchar_t* kDefIdProp = L"ClearMaxStyleDefId";

HBRUSH WhiteBrush() {
    static HBRUSH brush = CreateSolidBrush(RGB(255, 255, 255));
    return brush;
}

// 탭/리스트/스크롤 영역의 밝은 회색 (2027-01-01 사용자 지시: 어두운 색만 밝은 회색으로).
const COLORREF kLightGray = RGB(238, 241, 245);       // 탭 스트립 배경
const COLORREF kListGray = RGB(247, 248, 250);        // 리스트/트리/리스트박스 배경
HBRUSH LightGrayBrush() {
    static HBRUSH brush = CreateSolidBrush(kLightGray);
    return brush;
}
HBRUSH ListGrayBrush() {
    static HBRUSH brush = CreateSolidBrush(kListGray);
    return brush;
}

bool IsPushButton(HWND hWnd) {
    wchar_t cls[64] = {};
    if (!GetClassNameW(hWnd, cls, 64) || lstrcmpiW(cls, L"Button") != 0) return false;
    LONG_PTR style = GetWindowLongPtrW(hWnd, GWL_STYLE);
    LONG_PTR type = style & BS_TYPEMASK;
    return type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON || type == BS_OWNERDRAW;
}

// 기본 버튼 표시가 바뀌어도(BM_SETSTYLE) 오너드로우가 풀리지 않게 지킨다.
LRESULT CALLBACK ButtonSubclassProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                    UINT_PTR, DWORD_PTR) {
    if (msg == BM_SETSTYLE) {
        LONG_PTR type = (LONG_PTR)wParam & BS_TYPEMASK;
        if (type == BS_DEFPUSHBUTTON) {
            SetPropW(hWnd, kDefProp, (HANDLE)1);
            if (GetParent(hWnd)) SetPropW(GetParent(hWnd), kDefIdProp, (HANDLE)(INT_PTR)GetDlgCtrlID(hWnd));
        } else if (type == BS_PUSHBUTTON) RemovePropW(hWnd, kDefProp);
        wParam = (WPARAM)(((LONG_PTR)wParam & ~BS_TYPEMASK) | BS_OWNERDRAW);
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hWnd, ButtonSubclassProc, 1);
        RemovePropW(hWnd, kAppliedProp);
        RemovePropW(hWnd, kDefProp);
        RemovePropW(hWnd, kSubclassProp);
    }
    return DefSubclassProc(hWnd, msg, wParam, lParam);
}

// 탭 컨트롤 배경 지우기 색만 밝은 회색으로 바꾼다. 탭 그리기/동작은 기본 그대로다.
LRESULT CALLBACK TabSubclassProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                 UINT_PTR, DWORD_PTR) {
    if (msg == WM_ERASEBKGND) {
        RECT rc;
        GetClientRect(hWnd, &rc);
        FillRect((HDC)wParam, &rc, LightGrayBrush());
        return 1;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hWnd, TabSubclassProc, 2);
    return DefSubclassProc(hWnd, msg, wParam, lParam);
}

void ApplyLightColors(HWND hWnd) {
    wchar_t cls[64] = {};
    if (!GetClassNameW(hWnd, cls, 64)) return;
    if (lstrcmpiW(cls, L"SysTabControl32") == 0) {
        if (!GetPropW(hWnd, kSubclassProp)) {
            SetWindowSubclass(hWnd, TabSubclassProc, 2, 0);
            SetPropW(hWnd, kSubclassProp, (HANDLE)1);
        }
        InvalidateRect(hWnd, nullptr, TRUE);
    } else if (lstrcmpiW(cls, L"SysListView32") == 0) {
        // 배경색만 밝은 회색으로. Explorer 테마는 스크롤바를 밝게 만든다.
        ListView_SetBkColor(hWnd, kListGray);
        ListView_SetTextBkColor(hWnd, kListGray);
        SetWindowTheme(hWnd, L"Explorer", nullptr);
        if (HWND header = ListView_GetHeader(hWnd)) SetWindowTheme(header, L"ItemsView", nullptr);
        InvalidateRect(hWnd, nullptr, FALSE);
    } else if (lstrcmpiW(cls, L"SysTreeView32") == 0) {
        TreeView_SetBkColor(hWnd, kListGray);
        SetWindowTheme(hWnd, L"Explorer", nullptr);
        InvalidateRect(hWnd, nullptr, FALSE);
    } else if (lstrcmpiW(cls, L"ListBox") == 0) {
        SetWindowTheme(hWnd, L"Explorer", nullptr);
        InvalidateRect(hWnd, nullptr, FALSE);
    }
}

BOOL CALLBACK ApplyChild(HWND hWnd, LPARAM) {
    ApplyLightColors(hWnd);
    if (!IsPushButton(hWnd) || GetPropW(hWnd, kAppliedProp)) return TRUE;
    LONG_PTR style = GetWindowLongPtrW(hWnd, GWL_STYLE);
    if ((style & BS_TYPEMASK) == BS_DEFPUSHBUTTON) {
        SetPropW(hWnd, kDefProp, (HANDLE)1);
        // 오너드로우로 바꾸면 기본 버튼(Enter)이 사라지므로 ID를 부모에 기록한다.
        if (GetParent(hWnd)) SetPropW(GetParent(hWnd), kDefIdProp, (HANDLE)(INT_PTR)GetDlgCtrlID(hWnd));
    }
    SetWindowLongPtrW(hWnd, GWL_STYLE, (style & ~BS_TYPEMASK) | BS_OWNERDRAW);
    SetPropW(hWnd, kAppliedProp, (HANDLE)1);
    if (!GetPropW(hWnd, kSubclassProp)) {
        SetWindowSubclass(hWnd, ButtonSubclassProc, 1, 0);
        SetPropW(hWnd, kSubclassProp, (HANDLE)1);
    }
    InvalidateRect(hWnd, nullptr, FALSE);
    return TRUE;
}

void DrawButton(const DRAWITEMSTRUCT& dis) {
    RECT rc = dis.rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    // 더블 버퍼링: 메모리 DC에 완성한 뒤 한 번만 복사한다.
    HDC mem = CreateCompatibleDC(dis.hDC);
    HBITMAP bmp = CreateCompatibleBitmap(dis.hDC, w, h);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    FillRect(mem, &rc, WhiteBrush());

    bool disabled = (dis.itemState & ODS_DISABLED) != 0;
    bool pressed = (dis.itemState & ODS_SELECTED) != 0;
    bool focused = (dis.itemState & ODS_FOCUS) != 0;
    bool isDefault = GetPropW(dis.hwndItem, kDefProp) != nullptr;

    Gdiplus::Graphics g(mem);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

    const float radius = 6.0f;
    Gdiplus::GraphicsPath path;
    float x = (float)rc.left + 0.5f, y = (float)rc.top + 0.5f;
    float bw = (float)w - 1.0f, bh = (float)h - 1.0f;
    float d = radius * 2.0f;
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x + bw - d, y, d, d, 270, 90);
    path.AddArc(x + bw - d, y + bh - d, d, d, 0, 90);
    path.AddArc(x, y + bh - d, d, d, 90, 90);
    path.CloseFigure();

    Gdiplus::Color fill, border, textColor;
    if (disabled) {
        fill = Gdiplus::Color(255, 240, 242, 245);
        border = Gdiplus::Color(255, 214, 219, 226);
        textColor = Gdiplus::Color(255, 150, 156, 166);
    } else if (isDefault) {
        fill = pressed ? Gdiplus::Color(255, 37, 99, 205) : Gdiplus::Color(255, 45, 117, 240);
        border = fill;
        textColor = Gdiplus::Color(255, 255, 255, 255);
    } else {
        fill = pressed ? Gdiplus::Color(255, 232, 240, 254) : Gdiplus::Color(255, 255, 255, 255);
        border = Gdiplus::Color(255, 190, 201, 216);
        textColor = Gdiplus::Color(255, 24, 27, 33);
    }
    Gdiplus::SolidBrush fillBrush(fill);
    g.FillPath(&fillBrush, &path);
    Gdiplus::Pen pen(border, 1.0f);
    g.DrawPath(&pen, &path);

    wchar_t text[256] = {};
    GetWindowTextW(dis.hwndItem, text, 256);
    HFONT font = (HFONT)SendMessageW(dis.hwndItem, WM_GETFONT, 0, 0);
    HGDIOBJ oldFont = font ? SelectObject(mem, font) : nullptr;
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, RGB(textColor.GetR(), textColor.GetG(), textColor.GetB()));
    RECT textRc = rc;
    if (pressed) OffsetRect(&textRc, 0, 1);
    DrawTextW(mem, text, -1, &textRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (oldFont) SelectObject(mem, oldFont);

    if (focused && !disabled) {
        RECT focusRc = rc;
        InflateRect(&focusRc, -3, -3);
        SetTextColor(mem, isDefault ? RGB(255, 255, 255) : RGB(45, 117, 240));
        DrawFocusRect(mem, &focusRc);
    }

    BitBlt(dis.hDC, rc.left, rc.top, w, h, mem, rc.left, rc.top, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}
}  // namespace

namespace ClearMaxStyle {

void Apply(HWND hDlg) {
    if (!hDlg) return;
    static ULONG_PTR gdiplusToken = 0;
    if (!gdiplusToken) {
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&gdiplusToken, &input, nullptr);
    }
    EnumChildWindows(hDlg, ApplyChild, 0);
}

bool HandleMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, INT_PTR& result) {
    switch (message) {
        case WM_ERASEBKGND: {
            RECT rc;
            GetClientRect(hWnd, &rc);
            FillRect((HDC)wParam, &rc, WhiteBrush());
            result = TRUE;
            return true;
        }
        case WM_CTLCOLORLISTBOX: {
            HDC hdc = (HDC)wParam;
            SetBkColor(hdc, kListGray);
            SetTextColor(hdc, RGB(24, 27, 33));
            result = (INT_PTR)ListGrayBrush();
            return true;
        }
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wParam;
            SetBkColor(hdc, RGB(255, 255, 255));
            // 체크박스/라디오 글자색(비활성 포함)은 원래대로 둔다.
            wchar_t cls[64] = {};
            if (message == WM_CTLCOLORDLG ||
                (lParam && GetClassNameW((HWND)lParam, cls, 64) && lstrcmpiW(cls, L"Static") == 0 &&
                 IsWindowEnabled((HWND)lParam))) {
                SetTextColor(hdc, RGB(24, 27, 33));
            }
            result = (INT_PTR)WhiteBrush();
            return true;
        }
        case DM_GETDEFID: {
            INT_PTR defId = (INT_PTR)GetPropW(hWnd, kDefIdProp);
            if (defId) { result = MAKELONG((WORD)defId, DC_HASDEFID); return true; }
            return false;
        }
        case DM_SETDEFID:
            SetPropW(hWnd, kDefIdProp, (HANDLE)(INT_PTR)wParam);
            result = TRUE;
            return true;
        case WM_DRAWITEM: {
            const DRAWITEMSTRUCT* dis = (const DRAWITEMSTRUCT*)lParam;
            if (dis && dis->CtlType == ODT_BUTTON && GetPropW(dis->hwndItem, kAppliedProp)) {
                DrawButton(*dis);
                result = TRUE;
                return true;
            }
            return false;
        }
        default:
            return false;
    }
}

}  // namespace ClearMaxStyle

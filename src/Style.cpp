#include "Style.h"
#include <commctrl.h>
#include <uxtheme.h>
#include <gdiplus.h>
#include <string>
#include <vector>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "uxtheme.lib")

namespace {
const wchar_t* kAppliedProp = L"ClearMaxStyleApplied";
const wchar_t* kDefProp = L"ClearMaxStyleDefault";
const wchar_t* kSubclassProp = L"ClearMaxStyleSubclassed";
const wchar_t* kDefIdProp = L"ClearMaxStyleDefId";

// 색 규칙 (2027-01-01 사용자 확정):
// - 배경/리스트 내용/입력칸: 흰색
// - 탭 버튼/스크롤/콤보박스/헤더/그룹박스/진행바 트랙/비활성: 밝은 회색
// v1.39의 #EEF1F5/#F7F8FA는 흰색과 구분이 안 돼 "적용 안 됐다"는 실기 지적을 받았다.
// 테마가 덮어 그리는 요소(탭/스크롤바/콤보/헤더)는 서브클래스에서 직접 그린다.
const COLORREF kWhite = RGB(255, 255, 255);
const COLORREF kLightGray = RGB(231, 235, 240);    // #E7EBF0 기본 밝은 회색
const COLORREF kLightGraySel = RGB(215, 222, 232); // #D7DEE8 선택 탭
const COLORREF kLightGrayHot = RGB(223, 230, 239); // #DFE6EF 탭 호버
const COLORREF kBorder = RGB(195, 204, 216);       // #C3CCD8
const COLORREF kThumb = RGB(185, 194, 206);        // #B9C2CE 스크롤 썸
const COLORREF kThumbPressed = RGB(159, 176, 194); // #9FB0C2
const COLORREF kText = RGB(24, 27, 33);
const COLORREF kTextSub = RGB(58, 65, 76);
const COLORREF kTextDisabled = RGB(154, 161, 171);
const COLORREF kAccent = RGB(52, 124, 243);

HBRUSH BrushFor(COLORREF color) {
    static HBRUSH white = CreateSolidBrush(kWhite);
    static HBRUSH light = CreateSolidBrush(kLightGray);
    static HBRUSH sel = CreateSolidBrush(kLightGraySel);
    if (color == kWhite) return white;
    if (color == kLightGraySel) return sel;
    return light;
}
HBRUSH WhiteBrush() { return BrushFor(kWhite); }
HBRUSH LightGrayBrush() { return BrushFor(kLightGray); }

bool ClassIs(HWND hWnd, const wchar_t* name) {
    wchar_t cls[64] = {};
    return GetClassNameW(hWnd, cls, 64) && lstrcmpiW(cls, name) == 0;
}

bool IsPushButton(HWND hWnd) {
    if (!ClassIs(hWnd, L"Button")) return false;
    LONG_PTR type = GetWindowLongPtrW(hWnd, GWL_STYLE) & BS_TYPEMASK;
    return type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON || type == BS_OWNERDRAW;
}
bool IsGroupBox(HWND hWnd) {
    if (!ClassIs(hWnd, L"Button")) return false;
    return (GetWindowLongPtrW(hWnd, GWL_STYLE) & BS_TYPEMASK) == BS_GROUPBOX;
}

// 컨트롤 중심이 같은 부모의 그룹박스 안에 있는지 (라벨/체크박스 배경색 결정용)
bool InsideGroupBox(HWND hWnd) {
    HWND parent = GetParent(hWnd);
    if (!parent || IsGroupBox(hWnd)) return false;
    RECT rc;
    if (!GetWindowRect(hWnd, &rc)) return false;
    POINT center{(rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2};
    for (HWND child = GetWindow(parent, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (child == hWnd || !IsGroupBox(child)) continue;
        RECT grc;
        if (GetWindowRect(child, &grc) && PtInRect(&grc, center)) return true;
    }
    return false;
}

void FillColor(HDC dc, const RECT& rc, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
}
void FrameColor(HDC dc, const RECT& rc, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FrameRect(dc, &rc, brush);
    DeleteObject(brush);
}

// 둥근 사각형 채우기+테두리 (안티앨리어싱)
void RoundedRect(HDC dc, const RECT& rc, float radius, COLORREF fill, COLORREF border) {
    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    float x = (float)rc.left + 0.5f, y = (float)rc.top + 0.5f;
    float w = (float)(rc.right - rc.left) - 1.0f, h = (float)(rc.bottom - rc.top) - 1.0f;
    if (w <= 0 || h <= 0) return;
    float d = radius * 2.0f;
    if (d > h) d = h;
    if (d > w) d = w;
    Gdiplus::GraphicsPath path;
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x + w - d, y, d, d, 270, 90);
    path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    path.AddArc(x, y + h - d, d, d, 90, 90);
    path.CloseFigure();
    Gdiplus::SolidBrush fillBrush(Gdiplus::Color(255, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
    g.FillPath(&fillBrush, &path);
    Gdiplus::Pen pen(Gdiplus::Color(255, GetRValue(border), GetGValue(border), GetBValue(border)), 1.0f);
    g.DrawPath(&pen, &path);
}

HGDIOBJ SelectControlFont(HDC dc, HWND hWnd) {
    HFONT font = (HFONT)SendMessageW(hWnd, WM_GETFONT, 0, 0);
    return font ? SelectObject(dc, font) : nullptr;
}
void DrawLabel(HDC dc, HWND hWnd, const wchar_t* text, RECT rc, UINT format, COLORREF color) {
    HGDIOBJ oldFont = SelectControlFont(dc, hWnd);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &rc, format | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (oldFont) SelectObject(dc, oldFont);
}

// 클라이언트 영역 더블 버퍼링 페인트: 메모리 DC에 완성한 뒤 무효 영역만 복사한다.
template <typename DrawFn>
void PaintClient(HWND hWnd, DrawFn&& draw) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hWnd, &ps);
    RECT rc;
    GetClientRect(hWnd, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w > 0 && h > 0) {
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
        HGDIOBJ oldBmp = SelectObject(mem, bmp);
        draw(mem, rc);
        BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top,
               ps.rcPaint.right - ps.rcPaint.left, ps.rcPaint.bottom - ps.rcPaint.top,
               mem, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
        SelectObject(mem, oldBmp);
        DeleteObject(bmp);
        DeleteDC(mem);
    }
    EndPaint(hWnd, &ps);
}

bool SubclassOnce(HWND hWnd, SUBCLASSPROC proc, UINT_PTR id) {
    if (GetPropW(hWnd, kSubclassProp)) return false;
    if (!SetWindowSubclass(hWnd, proc, id, 0)) return false;
    SetPropW(hWnd, kSubclassProp, (HANDLE)1);
    return true;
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

// 탭: 테마가 배경 지우기 색을 덮어 그리므로 스트립과 탭 버튼을 직접 그린다.
void PaintTab(HWND hWnd, HDC dc, const RECT& rc) {
    FillColor(dc, rc, kWhite);
    RECT disp = rc;
    TabCtrl_AdjustRect(hWnd, FALSE, &disp);
    RECT strip{rc.left, rc.top, rc.right, disp.top};
    FillColor(dc, strip, kLightGray);
    // 페이지 프레임 테두리
    RECT frame{disp.left - 1, disp.top - 1, disp.right + 1, disp.bottom + 1};
    FrameColor(dc, frame, kBorder);

    int count = TabCtrl_GetItemCount(hWnd);
    int sel = TabCtrl_GetCurSel(hWnd);
    int hot = -1;
    for (int i = 0; i < count; ++i) {
        RECT item;
        if (!TabCtrl_GetItemRect(hWnd, i, &item)) continue;
        COLORREF fill = (i == sel) ? kLightGraySel : (i == hot ? kLightGrayHot : kLightGray);
        FillColor(dc, item, fill);
        // 좌/상/우 테두리, 선택 탭은 아래 테두리를 지워 페이지와 이어 보이게 한다
        RECT line = item;
        line.right = line.left + 1;
        FillColor(dc, line, kBorder);
        line = item;
        line.left = line.right - 1;
        FillColor(dc, line, kBorder);
        line = item;
        line.bottom = line.top + 1;
        FillColor(dc, line, kBorder);
        if (i != sel) {
            line = item;
            line.top = line.bottom - 1;
            FillColor(dc, line, kBorder);
        }
        wchar_t text[128] = {};
        TCITEMW tie{};
        tie.mask = TCIF_TEXT;
        tie.pszText = text;
        tie.cchTextMax = 128;
        TabCtrl_GetItem(hWnd, i, &tie);
        DrawLabel(dc, hWnd, text, item, DT_CENTER | DT_VCENTER,
                  (i == sel) ? kText : kTextSub);
        if (i == sel && GetFocus() == hWnd) {
            RECT focus = item;
            InflateRect(&focus, -3, -3);
            SetTextColor(dc, kAccent);
            DrawFocusRect(dc, &focus);
        }
    }
}
LRESULT CALLBACK TabSubclassProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                 UINT_PTR, DWORD_PTR) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PaintClient(hWnd, [&](HDC dc, const RECT& rc) { PaintTab(hWnd, dc, rc); });
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hWnd, TabSubclassProc, 2);
        RemovePropW(hWnd, kSubclassProp);
    }
    return DefSubclassProc(hWnd, msg, wParam, lParam);
}

// 리스트 헤더 행: 밝은 회색으로 직접 그린다 (정렬 화살표 유지).
void PaintHeader(HWND hWnd, HDC dc, const RECT& rc) {
    FillColor(dc, rc, kLightGray);
    int count = Header_GetItemCount(hWnd);
    for (int i = 0; i < count; ++i) {
        RECT item;
        if (!Header_GetItemRect(hWnd, i, &item)) continue;
        wchar_t text[128] = {};
        HDITEMW hdi{};
        hdi.mask = HDI_TEXT | HDI_FORMAT;
        hdi.pszText = text;
        hdi.cchTextMax = 128;
        Header_GetItem(hWnd, i, &hdi);
        RECT textRc = item;
        textRc.left += 6;
        textRc.right -= 4;
        UINT format = DT_LEFT | DT_VCENTER;
        if (hdi.fmt & HDF_CENTER) format = DT_CENTER | DT_VCENTER;
        else if (hdi.fmt & HDF_RIGHT) format = DT_RIGHT | DT_VCENTER;
        bool sorted = (hdi.fmt & (HDF_SORTUP | HDF_SORTDOWN)) != 0;
        if (sorted) textRc.right -= 14;
        DrawLabel(dc, hWnd, text, textRc, format, kText);
        if (sorted) {
            int cx = item.right - 10;
            int cy = (item.top + item.bottom) / 2;
            POINT pts[3];
            if (hdi.fmt & HDF_SORTUP) {
                pts[0] = {cx - 4, cy + 2}; pts[1] = {cx + 4, cy + 2}; pts[2] = {cx, cy - 3};
            } else {
                pts[0] = {cx - 4, cy - 2}; pts[1] = {cx + 4, cy - 2}; pts[2] = {cx, cy + 3};
            }
            HBRUSH brush = CreateSolidBrush(kTextSub);
            HPEN pen = CreatePen(PS_SOLID, 1, kTextSub);
            HGDIOBJ oldBrush = SelectObject(dc, brush);
            HGDIOBJ oldPen = SelectObject(dc, pen);
            Polygon(dc, pts, 3);
            SelectObject(dc, oldBrush);
            SelectObject(dc, oldPen);
            DeleteObject(brush);
            DeleteObject(pen);
        }
        RECT sep{item.right - 1, item.top + 3, item.right, item.bottom - 3};
        FillColor(dc, sep, kBorder);
    }
    RECT bottom{rc.left, rc.bottom - 1, rc.right, rc.bottom};
    FillColor(dc, bottom, kBorder);
}
LRESULT CALLBACK HeaderSubclassProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                    UINT_PTR, DWORD_PTR) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PaintClient(hWnd, [&](HDC dc, const RECT& rc) { PaintHeader(hWnd, dc, rc); });
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hWnd, HeaderSubclassProc, 3);
        RemovePropW(hWnd, kSubclassProp);
    }
    return DefSubclassProc(hWnd, msg, wParam, lParam);
}

// 콤보박스(닫힌 상태): 밝은 회색으로 직접 그린다. 드롭다운 목록은 WM_CTLCOLORLISTBOX.
void PaintCombo(HWND hWnd, HDC dc, const RECT& rc) {
    FillColor(dc, rc, kWhite);
    bool enabled = IsWindowEnabled(hWnd) != FALSE;
    bool open = SendMessageW(hWnd, CB_GETDROPPEDSTATE, 0, 0) != 0;
    bool focused = GetFocus() == hWnd;
    COLORREF fill = enabled ? kLightGray : RGB(238, 241, 245);
    COLORREF border = (focused || open) ? kAccent : kBorder;
    RoundedRect(dc, rc, 4.0f, fill, border);

    wchar_t text[512] = {};
    int sel = (int)SendMessageW(hWnd, CB_GETCURSEL, 0, 0);
    if (sel >= 0) {
        int len = (int)SendMessageW(hWnd, CB_GETLBTEXTLEN, sel, 0);
        if (len > 0 && len < 512) SendMessageW(hWnd, CB_GETLBTEXT, sel, (LPARAM)text);
    }
    if (!text[0]) GetWindowTextW(hWnd, text, 512);
    int btnW = GetSystemMetrics(SM_CXVSCROLL);
    RECT textRc{rc.left + 6, rc.top, rc.right - btnW - 2, rc.bottom};
    DrawLabel(dc, hWnd, text, textRc, DT_LEFT | DT_VCENTER,
              enabled ? kText : kTextDisabled);
    // 드롭다운 셰브론
    int cx = rc.right - btnW / 2;
    int cy = (rc.top + rc.bottom) / 2;
    HPEN pen = CreatePen(PS_SOLID, 2, enabled ? kTextSub : kTextDisabled);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    POINT pts[3] = {{cx - 4, cy - 2}, {cx, cy + 2}, {cx + 4, cy - 2}};
    Polyline(dc, pts, 3);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
    if (focused && enabled) {
        RECT focus = rc;
        InflateRect(&focus, -3, -3);
        SetTextColor(dc, kAccent);
        DrawFocusRect(dc, &focus);
    }
}
LRESULT CALLBACK ComboSubclassProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                   UINT_PTR, DWORD_PTR) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PaintClient(hWnd, [&](HDC dc, const RECT& rc) { PaintCombo(hWnd, dc, rc); });
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hWnd, ComboSubclassProc, 4);
        RemovePropW(hWnd, kSubclassProp);
        return DefSubclassProc(hWnd, msg, wParam, lParam);
    }
    LRESULT result = DefSubclassProc(hWnd, msg, wParam, lParam);
    switch (msg) {
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_ENABLE:
        case WM_SETTEXT:
        case CB_SETCURSEL:
        case CB_SHOWDROPDOWN:
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        default:
            break;
    }
    return result;
}

// 그룹박스: 내부를 밝은 회색 카드로 그린다. 캡션 배경은 흰색으로 유지한다.
void PaintGroupBox(HWND hWnd, HDC dc, const RECT& rc) {
    FillColor(dc, rc, kWhite);
    wchar_t text[256] = {};
    GetWindowTextW(hWnd, text, 256);
    HGDIOBJ oldFont = SelectControlFont(dc, hWnd);
    SIZE textSize{};
    GetTextExtentPoint32W(dc, text, lstrlenW(text), &textSize);
    if (oldFont) SelectObject(dc, oldFont);
    int borderTop = textSize.cy / 2;
    RECT box{rc.left, rc.top + borderTop, rc.right, rc.bottom};
    RoundedRect(dc, box, 6.0f, kLightGray, kBorder);
    if (text[0]) {
        RECT cap{rc.left + 6, rc.top, rc.left + 6 + textSize.cx + 8, rc.top + textSize.cy};
        FillColor(dc, cap, kWhite);
        RECT textRc{rc.left + 10, rc.top, cap.right, cap.bottom};
        DrawLabel(dc, hWnd, text, textRc, DT_LEFT | DT_VCENTER,
                  IsWindowEnabled(hWnd) ? kText : kTextDisabled);
    }
}
LRESULT CALLBACK GroupBoxSubclassProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                      UINT_PTR, DWORD_PTR) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PaintClient(hWnd, [&](HDC dc, const RECT& rc) { PaintGroupBox(hWnd, dc, rc); });
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hWnd, GroupBoxSubclassProc, 5);
        RemovePropW(hWnd, kSubclassProp);
    }
    return DefSubclassProc(hWnd, msg, wParam, lParam);
}

// 진행바: 트랙 밝은 회색, 채움 파랑.
void PaintProgress(HWND hWnd, HDC dc, const RECT& rc) {
    FillColor(dc, rc, kWhite);
    RoundedRect(dc, rc, 4.0f, kLightGray, kBorder);
    PBRANGE range{};
    SendMessageW(hWnd, PBM_GETRANGE, 0, (LPARAM)&range);
    int pos = (int)SendMessageW(hWnd, PBM_GETPOS, 0, 0);
    int span = range.iHigh - range.iLow;
    if (span > 0 && pos > range.iLow) {
        int innerW = (rc.right - rc.left) - 2;
        int fillW = innerW * (pos - range.iLow) / span;
        if (fillW > 0) {
            RECT fill{rc.left + 1, rc.top + 1, rc.left + 1 + fillW, rc.bottom - 1};
            COLORREF color = IsWindowEnabled(hWnd) ? kAccent : kThumb;
            RoundedRect(dc, fill, 3.0f, color, color);
        }
    }
}
LRESULT CALLBACK ProgressSubclassProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                      UINT_PTR, DWORD_PTR) {
    LONG_PTR style = GetWindowLongPtrW(hWnd, GWL_STYLE);
    if (style & PBS_MARQUEE) return DefSubclassProc(hWnd, msg, wParam, lParam);
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PaintClient(hWnd, [&](HDC dc, const RECT& rc) { PaintProgress(hWnd, dc, rc); });
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hWnd, ProgressSubclassProc, 6);
        RemovePropW(hWnd, kSubclassProp);
    }
    return DefSubclassProc(hWnd, msg, wParam, lParam);
}

// 스크롤바: 표준 컨트롤은 색 변경이 안 먹으므로 NC 영역을 직접 그린다.
// 썸 위치/크기는 GetScrollBarInfo의 실제 값을 써서 동작과 어긋나지 않게 한다.
void DrawArrow(HDC dc, const RECT& rc, int dir, bool enabled) {
    // dir: 0=up 1=down 2=left 3=right
    int cx = (rc.left + rc.right) / 2;
    int cy = (rc.top + rc.bottom) / 2;
    POINT pts[3];
    if (dir == 0) { pts[0] = {cx - 4, cy + 2}; pts[1] = {cx + 4, cy + 2}; pts[2] = {cx, cy - 3}; }
    else if (dir == 1) { pts[0] = {cx - 4, cy - 2}; pts[1] = {cx + 4, cy - 2}; pts[2] = {cx, cy + 3}; }
    else if (dir == 2) { pts[0] = {cx + 2, cy - 4}; pts[1] = {cx + 2, cy + 4}; pts[2] = {cx - 3, cy}; }
    else { pts[0] = {cx - 2, cy - 4}; pts[1] = {cx - 2, cy + 4}; pts[2] = {cx + 3, cy}; }
    COLORREF color = enabled ? RGB(107, 118, 132) : kBorder;
    HBRUSH brush = CreateSolidBrush(color);
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    Polygon(dc, pts, 3);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

void PaintScrollBar(HDC dc, const RECT& bar, const SCROLLBARINFO& sbi, bool vertical) {
    FillColor(dc, bar, kLightGray);
    int arrow = sbi.dxyLineButton;
    if (arrow <= 0) arrow = vertical ? GetSystemMetrics(SM_CYVSCROLL)
                                     : GetSystemMetrics(SM_CXHSCROLL);
    RECT first = bar, last = bar;
    if (vertical) {
        first.bottom = first.top + arrow;
        last.top = last.bottom - arrow;
    } else {
        first.right = first.left + arrow;
        last.left = last.right - arrow;
    }
    DrawArrow(dc, first, vertical ? 0 : 2, !(sbi.rgstate[1] & STATE_SYSTEM_UNAVAILABLE));
    DrawArrow(dc, last, vertical ? 1 : 3, !(sbi.rgstate[5] & STATE_SYSTEM_UNAVAILABLE));
    int thumbStart = sbi.xyThumbTop;
    int thumbEnd = sbi.xyThumbBottom;
    if (thumbEnd > thumbStart) {
        RECT thumb = bar;
        if (vertical) {
            thumb.top = bar.top + thumbStart;
            thumb.bottom = bar.top + thumbEnd;
            thumb.left += 2;
            thumb.right -= 2;
        } else {
            thumb.left = bar.left + thumbStart;
            thumb.right = bar.left + thumbEnd;
            thumb.top += 2;
            thumb.bottom -= 2;
        }
        COLORREF color = (sbi.rgstate[3] & STATE_SYSTEM_PRESSED) ? kThumbPressed : kThumb;
        RoundedRect(dc, thumb, 4.0f, color, color);
    }
}

void PaintNonClient(HWND hWnd) {
    RECT wr;
    if (!GetWindowRect(hWnd, &wr)) return;
    int w = wr.right - wr.left, h = wr.bottom - wr.top;
    if (w <= 0 || h <= 0) return;
    RECT cr;
    GetClientRect(hWnd, &cr);
    POINT clientOrigin{0, 0};
    ClientToScreen(hWnd, &clientOrigin);
    RECT clientInWindow{clientOrigin.x - wr.left, clientOrigin.y - wr.top,
                        clientOrigin.x - wr.left + (cr.right - cr.left),
                        clientOrigin.y - wr.top + (cr.bottom - cr.top)};

    HDC dc = GetWindowDC(hWnd);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    RECT whole{0, 0, w, h};
    FillColor(mem, whole, kWhite);
    FrameColor(mem, whole, kBorder);

    SCROLLBARINFO vInfo{};
    vInfo.cbSize = sizeof(vInfo);
    bool hasV = GetScrollBarInfo(hWnd, OBJID_VSCROLL, &vInfo) &&
                !(vInfo.rgstate[0] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN));
    SCROLLBARINFO hInfo{};
    hInfo.cbSize = sizeof(hInfo);
    bool hasH = GetScrollBarInfo(hWnd, OBJID_HSCROLL, &hInfo) &&
                !(hInfo.rgstate[0] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN));
    if (hasV) {
        RECT bar{vInfo.rcScrollBar.left - wr.left, vInfo.rcScrollBar.top - wr.top,
                 vInfo.rcScrollBar.right - wr.left, vInfo.rcScrollBar.bottom - wr.top};
        PaintScrollBar(mem, bar, vInfo, true);
    }
    if (hasH) {
        RECT bar{hInfo.rcScrollBar.left - wr.left, hInfo.rcScrollBar.top - wr.top,
                 hInfo.rcScrollBar.right - wr.left, hInfo.rcScrollBar.bottom - wr.top};
        PaintScrollBar(mem, bar, hInfo, false);
    }
    if (hasV && hasH) {
        RECT corner{vInfo.rcScrollBar.left - wr.left, hInfo.rcScrollBar.top - wr.top,
                    vInfo.rcScrollBar.right - wr.left, hInfo.rcScrollBar.bottom - wr.top};
        FillColor(mem, corner, kLightGray);
    }
    // 클라이언트 영역은 건드리지 않는다
    ExcludeClipRect(dc, clientInWindow.left, clientInWindow.top,
                    clientInWindow.right, clientInWindow.bottom);
    BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(hWnd, dc);
}

LRESULT CALLBACK ScrollSubclassProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                    UINT_PTR, DWORD_PTR) {
    if (msg == WM_NCPAINT) {
        PaintNonClient(hWnd);
        return 0;
    }
    if (msg == WM_NCACTIVATE) {
        PaintNonClient(hWnd);
        return TRUE;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hWnd, ScrollSubclassProc, 7);
        RemovePropW(hWnd, kSubclassProp);
    }
    return DefSubclassProc(hWnd, msg, wParam, lParam);
}

void ApplyLightColors(HWND hWnd) {
    if (ClassIs(hWnd, L"SysTabControl32")) {
        LONG_PTR style = GetWindowLongPtrW(hWnd, GWL_STYLE);
        if (!(style & WS_CLIPCHILDREN))
            SetWindowLongPtrW(hWnd, GWL_STYLE, style | WS_CLIPCHILDREN);
        SubclassOnce(hWnd, TabSubclassProc, 2);
        InvalidateRect(hWnd, nullptr, FALSE);
    } else if (ClassIs(hWnd, L"SysListView32")) {
        // 리스트 내용은 흰색, 헤더/스크롤만 밝은 회색
        ListView_SetBkColor(hWnd, kWhite);
        ListView_SetTextBkColor(hWnd, kWhite);
        SetWindowTheme(hWnd, L"Explorer", nullptr);
        if (HWND header = ListView_GetHeader(hWnd)) ApplyLightColors(header);
        SubclassOnce(hWnd, ScrollSubclassProc, 7);
        InvalidateRect(hWnd, nullptr, FALSE);
        RedrawWindow(hWnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
    } else if (ClassIs(hWnd, L"SysHeader32")) {
        SubclassOnce(hWnd, HeaderSubclassProc, 3);
        InvalidateRect(hWnd, nullptr, FALSE);
    } else if (ClassIs(hWnd, L"SysTreeView32")) {
        TreeView_SetBkColor(hWnd, kWhite);
        SetWindowTheme(hWnd, L"Explorer", nullptr);
        SubclassOnce(hWnd, ScrollSubclassProc, 7);
        InvalidateRect(hWnd, nullptr, FALSE);
        RedrawWindow(hWnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
    } else if (ClassIs(hWnd, L"ListBox") || ClassIs(hWnd, L"ComboLBox")) {
        SetWindowTheme(hWnd, L"Explorer", nullptr);
        SubclassOnce(hWnd, ScrollSubclassProc, 7);
        InvalidateRect(hWnd, nullptr, FALSE);
        RedrawWindow(hWnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
    } else if (ClassIs(hWnd, L"ComboBox")) {
        SubclassOnce(hWnd, ComboSubclassProc, 4);
        InvalidateRect(hWnd, nullptr, FALSE);
    } else if (ClassIs(hWnd, L"msctls_progress32")) {
        SubclassOnce(hWnd, ProgressSubclassProc, 6);
        InvalidateRect(hWnd, nullptr, FALSE);
    } else if (IsGroupBox(hWnd)) {
        SubclassOnce(hWnd, GroupBoxSubclassProc, 5);
        InvalidateRect(hWnd, nullptr, FALSE);
    } else if (ClassIs(hWnd, L"Edit")) {
        LONG_PTR style = GetWindowLongPtrW(hWnd, GWL_STYLE);
        if (style & (WS_VSCROLL | WS_HSCROLL)) {
            SubclassOnce(hWnd, ScrollSubclassProc, 7);
            RedrawWindow(hWnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
        }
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
    SubclassOnce(hWnd, ButtonSubclassProc, 1);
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
    FillColor(mem, rc, InsideGroupBox(dis.hwndItem) ? kLightGray : kWhite);

    bool disabled = (dis.itemState & ODS_DISABLED) != 0;
    bool pressed = (dis.itemState & ODS_SELECTED) != 0;
    bool focused = (dis.itemState & ODS_FOCUS) != 0;
    bool isDefault = GetPropW(dis.hwndItem, kDefProp) != nullptr;

    Gdiplus::Color fill, border, textColor;
    if (disabled) {
        fill = Gdiplus::Color(255, 231, 235, 240);
        border = Gdiplus::Color(255, 195, 204, 216);
        textColor = Gdiplus::Color(255, 154, 161, 171);
    } else if (isDefault) {
        fill = pressed ? Gdiplus::Color(255, 37, 99, 205) : Gdiplus::Color(255, 45, 117, 240);
        border = fill;
        textColor = Gdiplus::Color(255, 255, 255, 255);
    } else {
        fill = pressed ? Gdiplus::Color(255, 232, 240, 254) : Gdiplus::Color(255, 255, 255, 255);
        border = Gdiplus::Color(255, 190, 201, 216);
        textColor = Gdiplus::Color(255, 24, 27, 33);
    }
    {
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
        Gdiplus::SolidBrush fillBrush(fill);
        g.FillPath(&fillBrush, &path);
        Gdiplus::Pen pen(border, 1.0f);
        g.DrawPath(&pen, &path);
    }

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
            // 콤보 드롭다운 목록은 밝은 회색, 일반 리스트박스 내용은 흰색
            HWND ctrl = (HWND)lParam;
            HDC hdc = (HDC)wParam;
            bool comboList = ctrl && ClassIs(ctrl, L"ComboLBox");
            if (comboList) ApplyLightColors(ctrl);
            COLORREF bg = comboList ? kLightGray : kWhite;
            SetBkColor(hdc, bg);
            SetTextColor(hdc, kText);
            result = (INT_PTR)BrushFor(bg);
            return true;
        }
        case WM_CTLCOLOREDIT: {
            HWND ctrl = (HWND)lParam;
            HDC hdc = (HDC)wParam;
            bool enabled = ctrl && IsWindowEnabled(ctrl);
            COLORREF bg = enabled ? kWhite : kLightGray;
            SetBkColor(hdc, bg);
            SetTextColor(hdc, enabled ? kText : kTextDisabled);
            result = (INT_PTR)BrushFor(bg);
            return true;
        }
        case WM_CTLCOLORBTN: {
            // 체크박스/라디오/그룹박스 배경: 그룹박스 안이면 밝은 회색, 밖이면 흰색
            HWND ctrl = (HWND)lParam;
            HDC hdc = (HDC)wParam;
            COLORREF bg = (ctrl && (IsGroupBox(ctrl) || InsideGroupBox(ctrl)))
                              ? kLightGray : kWhite;
            SetBkColor(hdc, bg);
            SetTextColor(hdc, (ctrl && IsWindowEnabled(ctrl)) ? kText : kTextDisabled);
            result = (INT_PTR)BrushFor(bg);
            return true;
        }
        case WM_CTLCOLORSCROLLBAR: {
            HDC hdc = (HDC)wParam;
            SetBkColor(hdc, kLightGray);
            result = (INT_PTR)LightGrayBrush();
            return true;
        }
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC: {
            HWND ctrl = (HWND)lParam;
            HDC hdc = (HDC)wParam;
            COLORREF bg = kWhite;
            if (message == WM_CTLCOLORSTATIC && ctrl) {
                if (ClassIs(ctrl, L"Edit")) {
                    // 비활성/읽기전용 입력칸은 밝은 회색, 활성 입력칸은 흰색
                    bg = IsWindowEnabled(ctrl) ? kWhite : kLightGray;
                } else if (InsideGroupBox(ctrl)) {
                    bg = kLightGray;
                }
            }
            SetBkColor(hdc, bg);
            bool enabled = message == WM_CTLCOLORDLG || (ctrl && IsWindowEnabled(ctrl));
            SetTextColor(hdc, enabled ? kText : kTextDisabled);
            result = (INT_PTR)BrushFor(bg);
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

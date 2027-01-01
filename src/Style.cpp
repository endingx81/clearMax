#include "Style.h"
#include <commctrl.h>
#include <uxtheme.h>
#include <gdiplus.h>
#include <dwmapi.h>
#include <string>
#include <windowsx.h>
#include <vector>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "dwmapi.lib")

namespace {
const wchar_t* kAppliedProp = L"ClearMaxStyleApplied";
const wchar_t* kDefProp = L"ClearMaxStyleDefault";
const wchar_t* kSubclassProp = L"ClearMaxStyleSubclassed";
const wchar_t* kDefIdProp = L"ClearMaxStyleDefId";
const wchar_t* kHotBtnProp = L"ClearMaxStyleHotBtn";

// 디자인 규칙 (2027-01-01 사용자 확정, v1.43 카드 + v1.44 네모 모서리):
// 색만 밝게 하는 방식은 부족하다("이거 다 까망잖아, 2번째처럼 디자인을 해야지").
// tailremote 패널 카드 언어로 그린다: 흰 배경 위 흰 카드 + 옅은 테두리(#E5E7EB)
// + 부드러운 그림자, 섹션 제목은 작은 회색 글자, 본문은 순검정이 아닌 짙은
// 회색(#1F2937), 체크박스는 파란색, 버튼은 흰색(주요 버튼 파랑).
// 모서리는 전부 둥글게 하지 말고 네모 반듯하게 한다(v1.44 사용자 지시):
// 카드·버튼·탭·콤보·입력칸·체크박스·진행바 모두 반경 0, 알약 모양 금지.
// 회색 면으로 채우지 않는다. 테마가 덮어 그리는 요소는 서브클래스에서 직접 그린다.
const COLORREF kWhite = RGB(255, 255, 255);
const COLORREF kLightGray = RGB(249, 250, 251);    // #F9FAFB 아주 옅은 면(호버/비활성)
const COLORREF kLightGraySel = RGB(243, 244, 246); // #F3F4F6 선택 탭 옅은 중성 회색 (파란색 금지)
const COLORREF kLightGrayHot = RGB(249, 250, 251); // #F9FAFB 탭 호버
const COLORREF kBorder = RGB(229, 231, 235);       // #E5E7EB 카드 테두리
const COLORREF kBorderStrong = RGB(209, 213, 219); // #D1D5DB 체크박스/버튼 테두리
const COLORREF kThumb = RGB(209, 213, 219);        // #D1D5DB 스크롤 썸
const COLORREF kThumbPressed = RGB(156, 163, 175); // #9CA3AF
const COLORREF kText = RGB(31, 41, 55);            // #1F2937 본문
const COLORREF kTextSub = RGB(107, 114, 128);      // #6B7280 보조/섹션 제목
const COLORREF kTextDisabled = RGB(156, 163, 175); // #9CA3AF
const COLORREF kAccent = RGB(47, 111, 237);        // 파란 주요 색
const COLORREF kAccentPressed = RGB(37, 99, 205);

HBRUSH BrushFor(COLORREF color) {
    static HBRUSH white = CreateSolidBrush(kWhite);
    static HBRUSH light = CreateSolidBrush(kLightGray);
    static HBRUSH sel = CreateSolidBrush(kLightGraySel);
    if (color == kWhite) return white;
    if (color == kLightGraySel) return sel;
    return light;
}
HBRUSH WhiteBrush() { return BrushFor(kWhite); }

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

// 네모 사각형 채우기+테두리 (모서리 반경 0, v1.44 사용자 지시)
void SquareRect(HDC dc, const RECT& rc, COLORREF fill, COLORREF border) {
    FillColor(dc, rc, fill);
    FrameColor(dc, rc, border);
}

void SquareRectAlpha(HDC dc, const RECT& rc, BYTE alpha, COLORREF fill) {
    Gdiplus::Graphics g(dc);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    Gdiplus::SolidBrush brush(Gdiplus::Color(alpha, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
    g.FillRectangle(&brush, (float)rc.left, (float)rc.top,
                    (float)(rc.right - rc.left), (float)(rc.bottom - rc.top));
}

// 흰 카드: 부드러운 그림자(아래로 번지는 반투명 네모) + 흰 채움 + 옅은 테두리
void DrawCard(HDC dc, const RECT& rc) {
    RECT shadow = rc;
    OffsetRect(&shadow, 0, 3);
    SquareRectAlpha(dc, shadow, 12, RGB(17, 24, 39));
    shadow = rc;
    OffsetRect(&shadow, 0, 1);
    SquareRectAlpha(dc, shadow, 16, RGB(17, 24, 39));
    SquareRect(dc, rc, kWhite, kBorder);
}

void SquareStroke(HDC dc, const RECT& rc, COLORREF border, float width) {
    Gdiplus::Graphics g(dc);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    float x = (float)rc.left + 0.5f, y = (float)rc.top + 0.5f;
    float w = (float)(rc.right - rc.left) - 1.0f, h = (float)(rc.bottom - rc.top) - 1.0f;
    if (w <= 0 || h <= 0) return;
    Gdiplus::Pen pen(Gdiplus::Color(255, GetRValue(border), GetGValue(border), GetBValue(border)), width);
    g.DrawRectangle(&pen, x, y, w, h);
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

void DrawLabelBold(HDC dc, HWND hWnd, const wchar_t* text, RECT rc, UINT format, COLORREF color) {
    HFONT font = (HFONT)SendMessageW(hWnd, WM_GETFONT, 0, 0);
    LOGFONTW lf{};
    HFONT bold = nullptr;
    if (font && GetObjectW(font, sizeof(lf), &lf)) {
        lf.lfWeight = FW_SEMIBOLD;
        bold = CreateFontIndirectW(&lf);
    }
    HGDIOBJ oldFont = bold ? SelectObject(dc, bold) : SelectControlFont(dc, hWnd);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &rc, format | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (oldFont) SelectObject(dc, oldFont);
    if (bold) DeleteObject(bold);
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
    if (msg == WM_MOUSEMOVE || msg == WM_MOUSELEAVE) {
        bool hot = msg == WM_MOUSEMOVE;
        if (hot) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hWnd, 0};
            TrackMouseEvent(&tme);
        }
        if ((GetPropW(hWnd, kHotBtnProp) != nullptr) != hot) {
            if (hot) SetPropW(hWnd, kHotBtnProp, (HANDLE)1);
            else RemovePropW(hWnd, kHotBtnProp);
            InvalidateRect(hWnd, nullptr, FALSE);
        }
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hWnd, ButtonSubclassProc, 1);
        RemovePropW(hWnd, kAppliedProp);
        RemovePropW(hWnd, kDefProp);
        RemovePropW(hWnd, kSubclassProp);
        RemovePropW(hWnd, kHotBtnProp);
    }
    return DefSubclassProc(hWnd, msg, wParam, lParam);
}

// 탭: 배경색 없이 글자만으로 구분한다. 선택 탭은 볼드+짙은 회색, 나머지는
// 보조 회색, 탭 사이에는 옅은 회색 세로 구분선(|)을 하나씩 둔다(v1.45 사용자
// 지시). 탭 행은 아래 콘텐츠(카드·리스트·검색 라벨)의 왼쪽 정렬선에 맞게
// 오른쪽으로 밀어 그린다. 밀어 그린 만큼 컨트롤 기본 무효화(원래 위치)로는
// 오른쪽 끝이 안 덮여 클릭 직후 끝 글자가 잘려 보이므로, 선택이 바뀌는
// 메시지 뒤에는 탭 스트립 전체를 직접 무효화한다. 볼드 글자는 원래 폭보다
// 넓으므로 말줄임(DT_END_ELLIPSIS) 없이 넓힌 영역에 가운데로 그린다.
const wchar_t* kHotProp = L"ClearMaxStyleHotTab";
const int kTabShiftX = 13;  // 탭 행을 콘텐츠 왼쪽 정렬선에 맞추는 오른쪽 이동량
void InvalidateTabStrip(HWND hWnd) {
    RECT rc;
    GetClientRect(hWnd, &rc);
    RECT item;
    if (TabCtrl_GetItemCount(hWnd) > 0 && TabCtrl_GetItemRect(hWnd, 0, &item))
        rc.bottom = item.bottom + 2;
    InvalidateRect(hWnd, &rc, FALSE);
}
void PaintTab(HWND hWnd, HDC dc, const RECT& rc) {
    FillColor(dc, rc, kWhite);
    int count = TabCtrl_GetItemCount(hWnd);
    int sel = TabCtrl_GetCurSel(hWnd);
    int hot = (int)(INT_PTR)GetPropW(hWnd, kHotProp) - 1;
    for (int i = 0; i < count; ++i) {
        RECT item;
        if (!TabCtrl_GetItemRect(hWnd, i, &item)) continue;
        wchar_t text[128] = {};
        TCITEMW tie{};
        tie.mask = TCIF_TEXT;
        tie.pszText = text;
        tie.cchTextMax = 128;
        TabCtrl_GetItem(hWnd, i, &tie);
        // 볼드 폭까지 들어가는 영역: 항목보다 좌우로 넓혀 가운데 정렬한다.
        RECT textRc = item;
        OffsetRect(&textRc, kTabShiftX, 0);
        InflateRect(&textRc, 8, 0);
        if (i == sel) {
            HFONT font = (HFONT)SendMessageW(hWnd, WM_GETFONT, 0, 0);
            LOGFONTW lf{};
            HFONT bold = nullptr;
            if (font && GetObjectW(font, sizeof(lf), &lf)) {
                lf.lfWeight = FW_SEMIBOLD;
                bold = CreateFontIndirectW(&lf);
            }
            HGDIOBJ oldFont = bold ? SelectObject(dc, bold) : SelectControlFont(dc, hWnd);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, kText);
            DrawTextW(dc, text, -1, &textRc,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
            if (oldFont) SelectObject(dc, oldFont);
            if (bold) DeleteObject(bold);
        } else {
            HGDIOBJ oldFont = SelectControlFont(dc, hWnd);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, i == hot ? kText : kTextSub);
            DrawTextW(dc, text, -1, &textRc,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
            if (oldFont) SelectObject(dc, oldFont);
        }
        if (i + 1 < count) {
            int x = item.right + kTabShiftX;
            RECT sep{x, item.top + 6, x + 1, item.bottom - 6};
            FillColor(dc, sep, kBorderStrong);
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
    if (msg == WM_MOUSEMOVE || msg == WM_MOUSELEAVE) {
        int hot = -1;
        if (msg == WM_MOUSEMOVE) {
            TCHITTESTINFO ht{};
            ht.pt = {GET_X_LPARAM(lParam) - kTabShiftX, GET_Y_LPARAM(lParam)};
            hot = TabCtrl_HitTest(hWnd, &ht);
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hWnd, 0};
            TrackMouseEvent(&tme);
        }
        if ((int)(INT_PTR)GetPropW(hWnd, kHotProp) - 1 != hot) {
            SetPropW(hWnd, kHotProp, (HANDLE)(INT_PTR)(hot + 1));
            InvalidateTabStrip(hWnd);
        }
    }
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK) {
        // 그려진 탭 위치(오른쪽으로 밀림)와 클릭 영역을 일치시킨다.
        LPARAM shifted = MAKELPARAM(GET_X_LPARAM(lParam) - kTabShiftX, GET_Y_LPARAM(lParam));
        LRESULT result = DefSubclassProc(hWnd, msg, wParam, shifted);
        // 컨트롤 기본 무효화는 원래 위치만 덮어 밀린 오른쪽 끝이 잘려 보인다.
        InvalidateTabStrip(hWnd);
        return result;
    }
    if (msg == WM_KEYDOWN || msg == TCM_SETCURSEL || msg == WM_SETFOCUS ||
        msg == WM_KILLFOCUS) {
        LRESULT result = DefSubclassProc(hWnd, msg, wParam, lParam);
        InvalidateTabStrip(hWnd);
        return result;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hWnd, TabSubclassProc, 2);
        RemovePropW(hWnd, kSubclassProp);
        RemovePropW(hWnd, kHotProp);
    }
    return DefSubclassProc(hWnd, msg, wParam, lParam);
}

// 리스트 헤더 행: 흰 카드 안쪽, 작은 회색 글자로 직접 그린다 (정렬 화살표 유지).
void PaintHeader(HWND hWnd, HDC dc, const RECT& rc) {
    FillColor(dc, rc, kWhite);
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
        DrawLabel(dc, hWnd, text, textRc, format, kTextSub);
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
        RECT sep{item.right - 1, item.top + 5, item.right, item.bottom - 5};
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

// 콤보박스(닫힌 상태): 흰색 둥근 입력칸으로 직접 그린다. 드롭다운 목록은 WM_CTLCOLORLISTBOX.
void PaintCombo(HWND hWnd, HDC dc, const RECT& rc) {
    FillColor(dc, rc, kWhite);
    bool enabled = IsWindowEnabled(hWnd) != FALSE;
    bool open = SendMessageW(hWnd, CB_GETDROPPEDSTATE, 0, 0) != 0;
    bool focused = GetFocus() == hWnd;
    COLORREF fill = enabled ? kWhite : kLightGray;
    COLORREF border = (focused || open) ? kAccent : kBorderStrong;
    RECT box = rc;
    InflateRect(&box, -1, -1);
    SquareRect(dc, box, fill, border);

    wchar_t text[512] = {};
    int sel = (int)SendMessageW(hWnd, CB_GETCURSEL, 0, 0);
    if (sel >= 0) {
        int len = (int)SendMessageW(hWnd, CB_GETLBTEXTLEN, sel, 0);
        if (len > 0 && len < 512) SendMessageW(hWnd, CB_GETLBTEXT, sel, (LPARAM)text);
    }
    if (!text[0]) GetWindowTextW(hWnd, text, 512);
    int btnW = GetSystemMetrics(SM_CXVSCROLL);
    RECT textRc{rc.left + 10, rc.top, rc.right - btnW - 2, rc.bottom};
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
    (void)focused;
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

// 그룹박스: 회색 채움 대신 흰 카드(옅은 테두리+그림자+둥근 모서리)로 그리고,
// 섹션 제목은 카드 위에 작은 회색 글자로 둔다 (tailremote 카드).
void PaintGroupBox(HWND hWnd, HDC dc, const RECT& rc) {
    FillColor(dc, rc, kWhite);
    wchar_t text[256] = {};
    GetWindowTextW(hWnd, text, 256);
    // 제목은 본문보다 작게: 컨트롤 폰트를 90%로 줄인 회색 글자
    HFONT font = (HFONT)SendMessageW(hWnd, WM_GETFONT, 0, 0);
    LOGFONTW lf{};
    HFONT smallFont = nullptr;
    int titleH = 16;
    if (font && GetObjectW(font, sizeof(lf), &lf)) {
        titleH = lf.lfHeight < 0 ? -lf.lfHeight + 3 : lf.lfHeight + 3;
        lf.lfHeight = (LONG)(lf.lfHeight * 0.92);
        smallFont = CreateFontIndirectW(&lf);
    }
    RECT card{rc.left + 1, rc.top + titleH + 2, rc.right - 2, rc.bottom - 3};
    if (card.bottom > card.top + 8) DrawCard(dc, card);
    if (text[0]) {
        HGDIOBJ oldFont = smallFont ? SelectObject(dc, smallFont) : SelectControlFont(dc, hWnd);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, IsWindowEnabled(hWnd) ? kTextSub : kTextDisabled);
        RECT textRc{rc.left + 4, rc.top, rc.right - 4, rc.top + titleH};
        DrawTextW(dc, text, -1, &textRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (oldFont) SelectObject(dc, oldFont);
    }
    if (smallFont) DeleteObject(smallFont);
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

// 진행바: 네모 트랙(아주 옅은 회색), 채움 파랑.
void PaintProgress(HWND hWnd, HDC dc, const RECT& rc) {
    FillColor(dc, rc, kWhite);
    RECT track = rc;
    InflateRect(&track, -1, -2);
    SquareRect(dc, track, RGB(243, 244, 246), RGB(243, 244, 246));
    PBRANGE range{};
    SendMessageW(hWnd, PBM_GETRANGE, 0, (LPARAM)&range);
    int pos = (int)SendMessageW(hWnd, PBM_GETPOS, 0, 0);
    int span = range.iHigh - range.iLow;
    if (span > 0 && pos > range.iLow) {
        int innerW = (track.right - track.left);
        int fillW = innerW * (pos - range.iLow) / span;
        if (fillW > 0) {
            if (fillW < track.bottom - track.top) fillW = track.bottom - track.top;
            RECT fill{track.left, track.top, track.left + fillW, track.bottom};
            COLORREF color = IsWindowEnabled(hWnd) ? kAccent : kThumb;
            SquareRect(dc, fill, color, color);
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
    COLORREF color = enabled ? kTextDisabled : kBorder;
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
    FillColor(dc, bar, kWhite);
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
        SquareRect(dc, thumb, color, color);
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
        FillColor(mem, corner, kWhite);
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

bool IsCheckOrRadio(HWND hWnd) {
    if (!ClassIs(hWnd, L"Button")) return false;
    LONG_PTR type = GetWindowLongPtrW(hWnd, GWL_STYLE) & BS_TYPEMASK;
    return type == BS_CHECKBOX || type == BS_AUTOCHECKBOX || type == BS_3STATE ||
           type == BS_AUTO3STATE || type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON;
}
bool IsRadio(HWND hWnd) {
    LONG_PTR type = GetWindowLongPtrW(hWnd, GWL_STYLE) & BS_TYPEMASK;
    return type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON;
}

// 체크박스/라디오: 검은 체크 대신 파란 채움+흰 체크. 자동 토글 동작은 그대로 둔다.
void PaintCheck(HWND hWnd, HDC dc, const RECT& rc) {
    FillColor(dc, rc, kWhite);
    bool enabled = IsWindowEnabled(hWnd) != FALSE;
    LRESULT state = SendMessageW(hWnd, BM_GETCHECK, 0, 0);
    int h = rc.bottom - rc.top;
    int box = h - 2;
    if (box > 17) box = 17;
    if (box < 12) box = 12;
    int top = rc.top + (h - box) / 2;
    RECT boxRc{rc.left + 1, top, rc.left + 1 + box, top + box};
    if (IsRadio(hWnd)) {
        COLORREF border = state == BST_CHECKED ? kAccent : kBorderStrong;
        if (!enabled) border = kBorder;
        SquareRect(dc, boxRc, kWhite, border);
        if (state == BST_CHECKED) {
            RECT dot = boxRc;
            InflateRect(&dot, -box / 4, -box / 4);
            COLORREF fill = enabled ? kAccent : kTextDisabled;
            SquareRect(dc, dot, fill, fill);
        }
    } else if (state == BST_CHECKED || state == BST_INDETERMINATE) {
        COLORREF fill = enabled ? kAccent : kTextDisabled;
        SquareRect(dc, boxRc, fill, fill);
        HPEN pen = CreatePen(PS_SOLID, 2, kWhite);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        if (state == BST_CHECKED) {
            POINT pts[3] = {{boxRc.left + box / 5, boxRc.top + box / 2},
                            {boxRc.left + box * 2 / 5, boxRc.bottom - box / 4},
                            {boxRc.right - box / 5, boxRc.top + box / 4}};
            Polyline(dc, pts, 3);
        } else {
            POINT pts[2] = {{boxRc.left + box / 4, (boxRc.top + boxRc.bottom) / 2},
                            {boxRc.right - box / 4, (boxRc.top + boxRc.bottom) / 2}};
            Polyline(dc, pts, 2);
        }
        SelectObject(dc, oldPen);
        DeleteObject(pen);
    } else {
        SquareRect(dc, boxRc, kWhite, enabled ? kBorderStrong : kBorder);
    }
    wchar_t text[256] = {};
    GetWindowTextW(hWnd, text, 256);
    RECT textRc{boxRc.right + 7, rc.top, rc.right, rc.bottom};
    DrawLabel(dc, hWnd, text, textRc, DT_LEFT | DT_VCENTER,
              enabled ? kText : kTextDisabled);
    if (GetFocus() == hWnd && enabled) {
        RECT focus{rc.left, rc.top + 1, rc.right - 1, rc.bottom - 1};
        SquareStroke(dc, focus, kAccent, 1.0f);
    }
}
LRESULT CALLBACK CheckSubclassProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                   UINT_PTR, DWORD_PTR) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PaintClient(hWnd, [&](HDC dc, const RECT& rc) { PaintCheck(hWnd, dc, rc); });
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hWnd, CheckSubclassProc, 8);
        RemovePropW(hWnd, kSubclassProp);
        return DefSubclassProc(hWnd, msg, wParam, lParam);
    }
    LRESULT result = DefSubclassProc(hWnd, msg, wParam, lParam);
    switch (msg) {
        case BM_SETCHECK:
        case WM_LBUTTONUP:
        case WM_KEYUP:
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_ENABLE:
        case WM_SETTEXT:
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        default:
            break;
    }
    return result;
}

// 입력칸: 사각 검은 테두리 대신 둥근 옅은 테두리를 기본 페인트 위에 다시 그린다.
void DrawEditBorder(HWND hWnd) {
    RECT rc;
    GetClientRect(hWnd, &rc);
    HDC dc = GetDC(hWnd);
    // 둥근 모서리 바깥 네 귀퉁이를 흰색으로 정리
    FillColor(dc, RECT{rc.left, rc.top, rc.left + 7, rc.top + 7}, kWhite);
    FillColor(dc, RECT{rc.right - 7, rc.top, rc.right, rc.top + 7}, kWhite);
    FillColor(dc, RECT{rc.left, rc.bottom - 7, rc.left + 7, rc.bottom}, kWhite);
    FillColor(dc, RECT{rc.right - 7, rc.bottom - 7, rc.right, rc.bottom}, kWhite);
    bool focused = GetFocus() == hWnd;
    RECT box = rc;
    InflateRect(&box, -1, -1);
    SquareStroke(dc, box, focused ? kAccent : kBorderStrong, 1.0f);
    ReleaseDC(hWnd, dc);
}
LRESULT CALLBACK EditSubclassProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                  UINT_PTR, DWORD_PTR) {
    if (msg == WM_NCPAINT) return 0;
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hWnd, EditSubclassProc, 9);
        RemovePropW(hWnd, kSubclassProp);
        return DefSubclassProc(hWnd, msg, wParam, lParam);
    }
    LRESULT result = DefSubclassProc(hWnd, msg, wParam, lParam);
    if (msg == WM_PAINT || msg == WM_SETFOCUS || msg == WM_KILLFOCUS)
        DrawEditBorder(hWnd);
    return result;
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
        ListView_SetTextColor(hWnd, kText);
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
        TreeView_SetTextColor(hWnd, kText);
        SetWindowTheme(hWnd, L"Explorer", nullptr);
        SubclassOnce(hWnd, ScrollSubclassProc, 7);
        InvalidateRect(hWnd, nullptr, FALSE);
        RedrawWindow(hWnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
    } else if (ClassIs(hWnd, L"ListBox") || ClassIs(hWnd, L"ComboLBox")) {
        // 처음 한 번만 적용한다. WM_CTLCOLORLISTBOX는 그릴 때마다 오므로 여기서
        // 매번 무효화하면 다시 그리기->무효화가 반복돼 드롭다운이 심하게 깜빡인다.
        if (!SubclassOnce(hWnd, ScrollSubclassProc, 7)) return;
        SetWindowTheme(hWnd, L"Explorer", nullptr);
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
    } else if (IsCheckOrRadio(hWnd)) {
        SubclassOnce(hWnd, CheckSubclassProc, 8);
        InvalidateRect(hWnd, nullptr, FALSE);
    } else if (ClassIs(hWnd, L"Edit")) {
        LONG_PTR style = GetWindowLongPtrW(hWnd, GWL_STYLE);
        if (style & (WS_VSCROLL | WS_HSCROLL)) {
            SubclassOnce(hWnd, ScrollSubclassProc, 7);
            RedrawWindow(hWnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
        } else {
            // 사각 테두리를 없애고 네모 테두리를 직접 그린다. 글자 여백만 확보한다.
            SetWindowLongPtrW(hWnd, GWL_STYLE, style & ~WS_BORDER);
            LONG_PTR ex = GetWindowLongPtrW(hWnd, GWL_EXSTYLE);
            if (ex & WS_EX_CLIENTEDGE)
                SetWindowLongPtrW(hWnd, GWL_EXSTYLE, ex & ~WS_EX_CLIENTEDGE);
            SendMessageW(hWnd, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                         MAKELPARAM(8, 8));
            SubclassOnce(hWnd, EditSubclassProc, 9);
            SetWindowPos(hWnd, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
            InvalidateRect(hWnd, nullptr, FALSE);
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
    FillColor(mem, rc, kWhite);

    bool disabled = (dis.itemState & ODS_DISABLED) != 0;
    bool pressed = (dis.itemState & ODS_SELECTED) != 0;
    bool focused = (dis.itemState & ODS_FOCUS) != 0;
    bool isDefault = GetPropW(dis.hwndItem, kDefProp) != nullptr;
    bool hot = GetPropW(dis.hwndItem, kHotBtnProp) != nullptr;

    // 흰 네모 버튼 + 옅은 테두리 + 부드러운 그림자. 주요 버튼만 파랑.
    RECT btnRect = rc;
    InflateRect(&btnRect, -1, -2);
    COLORREF fill, border, textColor;
    if (disabled) {
        fill = kWhite; border = kBorder; textColor = kTextDisabled;
    } else if (isDefault) {
        fill = pressed ? kAccentPressed : kAccent; border = fill; textColor = kWhite;
    } else {
        fill = pressed ? RGB(243, 244, 246) : (hot ? kLightGray : kWhite);
        border = focused ? kAccent : kBorderStrong;
        textColor = kText;
    }
    if (!pressed && !disabled) {
        RECT shadow = btnRect;
        OffsetRect(&shadow, 0, 2);
        SquareRectAlpha(mem, shadow, 14, RGB(17, 24, 39));
    }
    SquareRect(mem, btnRect, fill, border);
    if (focused && !disabled && isDefault) {
        RECT focus = btnRect;
        InflateRect(&focus, 1, 1);
        SquareStroke(mem, focus, kAccent, 1.0f);
    }

    wchar_t text[256] = {};
    GetWindowTextW(dis.hwndItem, text, 256);
    HFONT font = (HFONT)SendMessageW(dis.hwndItem, WM_GETFONT, 0, 0);
    HGDIOBJ oldFont = font ? SelectObject(mem, font) : nullptr;
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, textColor);
    RECT textRc = btnRect;
    if (pressed) OffsetRect(&textRc, 0, 1);
    DrawTextW(mem, text, -1, &textRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (oldFont) SelectObject(mem, oldFont);

    BitBlt(dis.hDC, rc.left, rc.top, w, h, mem, rc.left, rc.top, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}
}  // namespace

namespace ClearMaxStyle {

void Apply(HWND hDlg) {
    if (!hDlg) return;
    // 창 모서리도 네모 반듯하게 (Windows 11 둥근 창 모서리 끄기, 구버전에서는 무시됨)
    {
        DWORD corner = 1;  // DWMWCP_DONOTROUND
        DwmSetWindowAttribute(hDlg, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));
    }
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
            // 드롭다운 목록 스타일은 처음 한 번만 적용한다(매 페인트 무효화 금지).
            if (comboList && !GetPropW(ctrl, kSubclassProp)) ApplyLightColors(ctrl);
            COLORREF bg = kWhite;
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
            // 체크박스/라디오/그룹박스 배경은 카드와 같은 흰색
            HWND ctrl = (HWND)lParam;
            HDC hdc = (HDC)wParam;
            COLORREF bg = kWhite;
            SetBkColor(hdc, bg);
            SetTextColor(hdc, (ctrl && IsWindowEnabled(ctrl)) ? kText : kTextDisabled);
            result = (INT_PTR)BrushFor(bg);
            return true;
        }
        case WM_CTLCOLORSCROLLBAR: {
            HDC hdc = (HDC)wParam;
            SetBkColor(hdc, kWhite);
            result = (INT_PTR)WhiteBrush();
            return true;
        }
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC: {
            HWND ctrl = (HWND)lParam;
            HDC hdc = (HDC)wParam;
            COLORREF bg = kWhite;
            bool labelColon = false;
            if (message == WM_CTLCOLORSTATIC && ctrl) {
                if (ClassIs(ctrl, L"Edit")) {
                    bg = IsWindowEnabled(ctrl) ? kWhite : kLightGray;
                } else {
                    // "검색:" 같은 짧은 라벨은 작은 회색 글자로
                    wchar_t text[128] = {};
                    int len = GetWindowTextW(ctrl, text, 128);
                    labelColon = len > 0 && len <= 12 &&
                                 (text[len - 1] == L':' || text[len - 1] == L'\uFF1A');
                }
            }
            SetBkColor(hdc, bg);
            bool enabled = message == WM_CTLCOLORDLG || (ctrl && IsWindowEnabled(ctrl));
            SetTextColor(hdc, !enabled ? kTextDisabled : (labelColon ? kTextSub : kText));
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

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "Theme.h"
#include "resource.h"
#include <commctrl.h>
#include <uxtheme.h>
#include <objidl.h>
#include <gdiplus.h>
#include <string>
#include <vector>
#include <algorithm>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "comctl32.lib")

using namespace Gdiplus;

namespace {

// ---- 공통 팔레트 (tailremote 패널 기준) ----
constexpr COLORREF kBg       = RGB(0xFF, 0xFF, 0xFF); // #FFFFFF
constexpr COLORREF kText     = RGB(0x18, 0x1B, 0x21); // #181B21
constexpr COLORREF kSubText  = RGB(0x70, 0x76, 0x81); // #707681
constexpr COLORREF kAccent   = RGB(0x34, 0x7C, 0xF3); // #347CF3
constexpr COLORREF kBorder   = RGB(0xDD, 0xE1, 0xE8); // #DDE1E8
constexpr COLORREF kTrack    = RGB(0xEE, 0xF1, 0xF5);
constexpr COLORREF kDisabled = RGB(0x9A, 0xA1, 0xAD);
constexpr COLORREF kDanger   = RGB(0xD6, 0x45, 0x45);

Color C(COLORREF c, BYTE a = 255) { return Color(a, GetRValue(c), GetGValue(c), GetBValue(c)); }

void EnsureGdiPlus() {
    static ULONG_PTR token = 0;
    if (!token) {
        GdiplusStartupInput input;
        GdiplusStartup(&token, &input, nullptr);
    }
}

int Dpi(HWND h) {
    UINT d = GetDpiForWindow(h);
    return d ? (int)d : 96;
}
float Scale(HWND h, float v) { return v * Dpi(h) / 96.0f; }

// 둥근 사각형 경로. rect는 0.5px 안쪽 정렬된 좌표로 넘겨 계단을 없앤다.
void AddRoundRect(GraphicsPath& path, RectF r, float radius) {
    float d = radius * 2.0f;
    if (d > r.Width) d = r.Width;
    if (d > r.Height) d = r.Height;
    path.AddArc(r.X, r.Y, d, d, 180, 90);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    path.CloseFigure();
}

// 컨트롤 사각형에서 0.5px 안쪽으로 정렬한 둥근 테두리 사각형
RectF InsetHalf(const RECT& rc, float extra = 0.0f) {
    return RectF(rc.left + 0.5f + extra, rc.top + 0.5f + extra,
                 (rc.right - rc.left) - 1.0f - extra * 2.0f,
                 (rc.bottom - rc.top) - 1.0f - extra * 2.0f);
}

Graphics* MakeGraphics(HDC hdc) {
    Graphics* g = new Graphics(hdc);
    g->SetSmoothingMode(SmoothingModeAntiAlias);
    g->SetPixelOffsetMode(PixelOffsetModeHalf);
    return g;
}

// 더블 버퍼링: 메모리 DC에 완성한 뒤 무효 영역만 한 번 복사한다.
// 배경을 먼저 지우고 다시 그리는 중간 단계가 화면에 보이지 않아 깜빡임이 없다.
struct DoubleBuffer {
    HDC target = nullptr;
    HDC dc = nullptr;
    HBITMAP bmp = nullptr;
    HBITMAP oldBmp = nullptr;
    DoubleBuffer(HDC t, int width, int height) : target(t) {
        if (width <= 0) width = 1;
        if (height <= 0) height = 1;
        dc = CreateCompatibleDC(t);
        bmp = CreateCompatibleBitmap(t, width, height);
        oldBmp = (HBITMAP)SelectObject(dc, bmp);
    }
    ~DoubleBuffer() {
        SelectObject(dc, oldBmp);
        DeleteObject(bmp);
        DeleteDC(dc);
    }
    void Flush(const RECT& rc) {
        BitBlt(target, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
               dc, rc.left, rc.top, SRCCOPY);
    }
};

// 둥근 모서리 바깥(네 귀퉁이)을 흰색으로 지워 사각 모서리가 남지 않게 한다.
void ClearCorners(Graphics& g, const RECT& rc, float radius) {
    GraphicsPath round;
    AddRoundRect(round, InsetHalf(rc), radius);
    Region region(Rect(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top));
    region.Exclude(&round);
    SolidBrush white(C(kBg));
    g.FillRegion(&white, &region);
}

void StrokeRound(Graphics& g, const RECT& rc, float radius, COLORREF color, float width = 1.0f, BYTE alpha = 255) {
    GraphicsPath path;
    AddRoundRect(path, InsetHalf(rc), radius);
    Pen pen(C(color, alpha), width);
    g.DrawPath(&pen, &path);
}

HFONT MakeFont(HWND h, int pointSize, int weight) {
    int hgt = -MulDiv(pointSize, Dpi(h), 72);
    return CreateFontW(hgt, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

std::wstring WindowText(HWND h) {
    int len = GetWindowTextLengthW(h);
    std::wstring s(len + 1, L'\0');
    GetWindowTextW(h, &s[0], len + 1);
    s.resize(len);
    return s;
}

std::wstring ClassName(HWND h) {
    wchar_t buf[64] = {0};
    GetClassNameW(h, buf, 64);
    return buf;
}

bool IsPrimaryButton(int id) {
    switch (id) {
        case IDC_BTN_UNINSTALL:
        case IDC_BTN_CLEAN_ALL:
        case IDC_BTN_SCAN:
        case IDC_BTN_ANALYZER_SCAN:
        case IDC_BTN_RECOVER:
        case IDC_BTN_SAVE_CONFIG:
        case IDC_BTN_STANDALONE_START:
        case IDC_BTN_STARTUP_ENABLE:
            return true;
        default:
            return false;
    }
}

bool IsDangerButton(int id) {
    switch (id) {
        case IDC_BTN_FORCE_REMOVE:
        case IDC_BTN_WIPE_FREESPACE:
        case IDC_BTN_STARTUP_DELETE:
        case IDC_BTN_STARTUP_CLEANUP:
            return true;
        default:
            return false;
    }
}

enum class Kind { Button, Field, GroupBox, Progress, Tab, Header };
constexpr UINT_PTR kSubclassId = 0xC1EA;

const wchar_t* kHoverProp = L"CMThemeHover";
const wchar_t* kHoverTabProp = L"CMThemeHoverTab"; // 탭 호버 인덱스+1
const wchar_t* kAppliedProp = L"CMThemeApplied";
const wchar_t* kDefIdProp = L"CMThemeDefId"; // 오너드로우로 바뀐 기본 버튼 ID 보존

// ---- 필드(입력/콤보/리스트/트리) 둥근 테두리 오버레이 ----
// EDITTEXT 매크로는 WS_BORDER를 자동 추가하므로 Apply에서 먼저 제거한다.
// 내부 입력 창이 사각으로 그려도, 테두리는 0.5px 안쪽 정렬로 그 위에 그리고
// 모서리 바깥은 흰색으로 지워 잘림/덮임이 없게 한다.
bool IsBigField(HWND h) {
    std::wstring cls = ClassName(h);
    return cls == L"SysListView32" || cls == L"SysTreeView32" || cls == L"ListBox";
}

// 큰 필드(리스트/트리)는 둥근 테두리를 스크롤 영역 안에 그리면 스크롤 비트블릿이
// 테두리 선을 끌고 올라가 잔상이 남는다. 대신 창 영역 자체를 둥글게 클리핑하고
// 테두리는 부모가 바깥에서 그린다(PaintDialog).
void UpdateFieldRegion(HWND h) {
    RECT rc;
    GetWindowRect(h, &rc);
    int w = rc.right - rc.left;
    int ht = rc.bottom - rc.top;
    if (w <= 2 || ht <= 2) return;
    int d = (int)(Scale(h, 10.0f) * 2.0f);
    HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, ht + 1, d, d);
    SetWindowRgn(h, rgn, TRUE); // 시스템이 소유권을 가져간다
}

void InvalidateParentRing(HWND h) {
    HWND parent = GetParent(h);
    if (!parent) return;
    RECT rc;
    GetWindowRect(h, &rc);
    MapWindowPoints(HWND_DESKTOP, parent, (LPPOINT)&rc, 2);
    InflateRect(&rc, 5, 5);
    InvalidateRect(parent, &rc, FALSE);
}

// 단일행 EDIT는 EM_SETRECT의 top을 무시해 박스가 폰트보다 높으면 글자가 위에 붙는다
// (tailremote/clearMax 실측). 검색창은 ES_MULTILINE으로 만들고 포맷 사각형 top을
// (박스 높이 - 폰트 줄 높이)/2 로 잡아 글자 중심을 박스 중심에 맞춘다.
void CenterEditText(HWND h) {
    RECT rc;
    GetClientRect(h, &rc);
    int height = rc.bottom - rc.top;
    if (height <= 0) return;
    HFONT font = (HFONT)SendMessageW(h, WM_GETFONT, 0, 0);
    HDC hdc = GetDC(h);
    HFONT old = font ? (HFONT)SelectObject(hdc, font) : nullptr;
    TEXTMETRICW tm = {};
    GetTextMetricsW(hdc, &tm);
    if (old) SelectObject(hdc, old);
    ReleaseDC(h, hdc);
    int lineH = tm.tmHeight > 0 ? tm.tmHeight : (int)Scale(h, 16.0f);
    DWORD margins = (DWORD)SendMessageW(h, EM_GETMARGINS, 0, 0);
    int left = LOWORD(margins), right = HIWORD(margins);
    if (left <= 0) left = (int)Scale(h, 9.0f);
    if (right <= 0) right = (int)Scale(h, 9.0f);
    int top = (height - lineH) / 2;
    if (top < 0) top = 0;
    RECT fmt = { left, top, rc.right - right, top + lineH };
    if (fmt.right <= fmt.left) fmt.right = rc.right;
    SendMessageW(h, EM_SETRECT, 0, (LPARAM)&fmt);
}

void PaintFieldOverlay(HWND h) {
    if (IsBigField(h)) return; // 큰 필드는 부모가 테두리를 그린다
    RECT rc;
    GetClientRect(h, &rc);
    if (rc.right <= 2 || rc.bottom <= 2) return;
    std::wstring cls = ClassName(h);
    bool big = false;
    float radius = Scale(h, big ? 10.0f : 7.0f);
    if (radius > (rc.bottom - rc.top) / 2.0f) radius = (rc.bottom - rc.top) / 2.0f;

    bool focused = (GetFocus() == h);
    if (!focused && cls == L"ComboBox") {
        COMBOBOXINFO info = { sizeof(info) };
        if (GetComboBoxInfo(h, &info) && info.hwndItem && GetFocus() == info.hwndItem) focused = true;
    }
    HDC hdc = GetDC(h);
    Graphics* g = MakeGraphics(hdc);
    ClearCorners(*g, rc, radius);
    StrokeRound(*g, rc, radius, focused ? kAccent : kBorder, focused ? 1.6f : 1.1f);
    delete g;
    int id = GetDlgCtrlID(h);
    if (cls == L"Edit" && (id == IDC_EDIT_PROG_SEARCH || id == IDC_EDIT_REC_SEARCH) &&
        GetWindowTextLengthW(h) == 0) {
        // 플레이스홀더도 입력 글자와 같은 중심선에 그린다.
        DWORD margins = (DWORD)SendMessageW(h, EM_GETMARGINS, 0, 0);
        int left = LOWORD(margins);
        if (left <= 0) left = (int)Scale(h, 9.0f);
        RECT tr = { left, rc.top, rc.right, rc.bottom };
        HFONT font = (HFONT)SendMessageW(h, WM_GETFONT, 0, 0);
        HFONT old = font ? (HFONT)SelectObject(hdc, font) : nullptr;
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, kSubText);
        DrawTextW(hdc, L"검색", -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        if (old) SelectObject(hdc, old);
    }
    ReleaseDC(h, hdc);
}

void PaintProgress(HWND h) {
    PAINTSTRUCT ps;
    HDC target = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    DoubleBuffer buf(target, rc.right, rc.bottom);
    HDC hdc = buf.dc;
    FillRect(hdc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
    float radius = Scale(h, 7.0f);
    if (radius > (rc.bottom - rc.top) / 2.0f) radius = (rc.bottom - rc.top) / 2.0f;

    PBRANGE range = {0, 100};
    SendMessageW(h, PBM_GETRANGE, TRUE, (LPARAM)&range);
    int pos = (int)SendMessageW(h, PBM_GETPOS, 0, 0);
    double frac = 0.0;
    if (range.iHigh > range.iLow) frac = double(pos - range.iLow) / double(range.iHigh - range.iLow);
    frac = std::max(0.0, std::min(1.0, frac));

    Graphics* g = MakeGraphics(hdc);
    GraphicsPath track;
    AddRoundRect(track, InsetHalf(rc), radius);
    SolidBrush trackBrush(C(kTrack));
    g->FillPath(&trackBrush, &track);
    if (frac > 0.0) {
        float w = (float)((rc.right - rc.left - 1) * frac);
        RectF fillRc(rc.left + 0.5f, rc.top + 0.5f, w, (rc.bottom - rc.top) - 1.0f);
        GraphicsPath clip;
        AddRoundRect(clip, InsetHalf(rc), radius);
        g->SetClip(&clip);
        LinearGradientBrush grad(PointF((REAL)rc.left, (REAL)rc.top),
                                 PointF((REAL)rc.right, (REAL)rc.top),
                                 C(RGB(0x2D, 0x75, 0xF0)), C(RGB(0x3A, 0x82, 0xF6)));
        g->FillRectangle(&grad, fillRc);
        g->ResetClip();
    }
    StrokeRound(*g, rc, radius, kBorder, 1.0f);
    delete g;
    buf.Flush(ps.rcPaint);
    EndPaint(h, &ps);
}

void PaintGroupBox(HWND h) {
    PAINTSTRUCT ps;
    HDC target = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    DoubleBuffer buf(target, rc.right, rc.bottom);
    HDC hdc = buf.dc;
    FillRect(hdc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));

    std::wstring title = WindowText(h);
    HFONT font = MakeFont(h, 9, FW_SEMIBOLD);
    HFONT oldFont = (HFONT)SelectObject(hdc, font);
    SIZE ts = {0, 0};
    if (!title.empty()) GetTextExtentPoint32W(hdc, title.c_str(), (int)title.size(), &ts);
    SelectObject(hdc, oldFont);

    int titleH = ts.cy > 0 ? ts.cy : Scale(h, 16.0f);
    RECT card = rc;
    card.top += titleH / 2; // 제목이 상단 테두리 위에 얹히는 카드
    float radius = Scale(h, 10.0f);
    Graphics* g = MakeGraphics(hdc);
    GraphicsPath path;
    AddRoundRect(path, InsetHalf(card), radius);
    SolidBrush white(C(kBg));
    g->FillPath(&white, &path);
    Pen pen(C(kBorder), 1.1f);
    g->DrawPath(&pen, &path);
    delete g;

    if (!title.empty()) {
        int tx = rc.left + (int)Scale(h, 12.0f);
        RECT tr = { tx - 4, rc.top, tx + ts.cx + 4, rc.top + titleH };
        FillRect(hdc, &tr, (HBRUSH)GetStockObject(WHITE_BRUSH)); // 테두리선 위에 제목 배경
        oldFont = (HFONT)SelectObject(hdc, font);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, kText);
        TextOutW(hdc, tx, rc.top, title.c_str(), (int)title.size());
        SelectObject(hdc, oldFont);
    }
    DeleteObject(font);
    buf.Flush(ps.rcPaint);
    EndPaint(h, &ps);
}

void PaintHeader(HWND h) {
    PAINTSTRUCT ps;
    HDC target = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    DoubleBuffer buf(target, rc.right, rc.bottom);
    HDC hdc = buf.dc;
    FillRect(hdc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
    HFONT font = MakeFont(h, 9, FW_SEMIBOLD);
    HFONT oldFont = (HFONT)SelectObject(hdc, font);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, kSubText);
    int count = (int)SendMessageW(h, HDM_GETITEMCOUNT, 0, 0);
    for (int i = 0; i < count; ++i) {
        RECT ir;
        if (!SendMessageW(h, HDM_GETITEMRECT, i, (LPARAM)&ir)) continue;
        wchar_t buf[128] = {0};
        HDITEMW item = {0};
        item.mask = HDI_TEXT | HDI_FORMAT;
        item.pszText = buf;
        item.cchTextMax = 128;
        SendMessageW(h, HDM_GETITEMW, i, (LPARAM)&item);
        RECT tr = ir;
        tr.left += (int)Scale(h, 8.0f);
        tr.right -= (int)Scale(h, (item.fmt & (HDF_SORTUP | HDF_SORTDOWN)) ? 14.0f : 8.0f);
        UINT fmt = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS;
        if (item.fmt & HDF_RIGHT) fmt |= DT_RIGHT;
        else if (item.fmt & HDF_CENTER) fmt |= DT_CENTER;
        else fmt |= DT_LEFT;
        DrawTextW(hdc, buf, -1, &tr, fmt);
        // 정렬 화살표
        if (item.fmt & (HDF_SORTUP | HDF_SORTDOWN)) {
            bool up = (item.fmt & HDF_SORTUP) != 0;
            int cx = ir.right - (int)Scale(h, 9.0f);
            int cy = (ir.top + ir.bottom) / 2;
            int s = (int)Scale(h, 4.0f);
            POINT pts[3];
            if (up) { pts[0] = {cx - s, cy + s / 2}; pts[1] = {cx + s, cy + s / 2}; pts[2] = {cx, cy - s / 2 - 1}; }
            else    { pts[0] = {cx - s, cy - s / 2}; pts[1] = {cx + s, cy - s / 2}; pts[2] = {cx, cy + s / 2 + 1}; }
            HBRUSH br = CreateSolidBrush(kAccent);
            HPEN pn = CreatePen(PS_SOLID, 1, kAccent);
            HBRUSH ob = (HBRUSH)SelectObject(hdc, br);
            HPEN op = (HPEN)SelectObject(hdc, pn);
            Polygon(hdc, pts, 3);
            SelectObject(hdc, ob);
            SelectObject(hdc, op);
            DeleteObject(br);
            DeleteObject(pn);
        }
        if (i + 1 < count) { // 열 구분선
            HPEN pn = CreatePen(PS_SOLID, 1, kBorder);
            HPEN op = (HPEN)SelectObject(hdc, pn);
            MoveToEx(hdc, ir.right - 1, ir.top + 4, nullptr);
            LineTo(hdc, ir.right - 1, ir.bottom - 4);
            SelectObject(hdc, op);
            DeleteObject(pn);
        }
    }
    SelectObject(hdc, oldFont);
    DeleteObject(font);
    // 하단 구분선
    HPEN pn = CreatePen(PS_SOLID, 1, kBorder);
    HPEN op = (HPEN)SelectObject(hdc, pn);
    MoveToEx(hdc, rc.left, rc.bottom - 1, nullptr);
    LineTo(hdc, rc.right, rc.bottom - 1);
    SelectObject(hdc, op);
    DeleteObject(pn);
    buf.Flush(ps.rcPaint);
    EndPaint(h, &ps);
}

void DrawTab(const DRAWITEMSTRUCT& dis);

int TabStripBottom(HWND h) {
    int bottom = 0;
    int count = TabCtrl_GetItemCount(h);
    for (int i = 0; i < count; ++i) {
        RECT ir;
        if (TabCtrl_GetItemRect(h, i, &ir) && ir.bottom > bottom) bottom = ir.bottom;
    }
    return bottom > 0 ? bottom + 6 : 0;
}

void PaintTabStrip(HWND h) {
    PAINTSTRUCT ps;
    HDC target = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    // 탭 스트립 영역만 그린다. 페이지 영역까지 지우면 화면 전체가 깜빡인다.
    int stripBottom = TabStripBottom(h);
    if (stripBottom <= 0 || stripBottom > rc.bottom) stripBottom = rc.bottom;
    RECT strip = { rc.left, rc.top, rc.right, stripBottom };
    DoubleBuffer buf(target, rc.right, stripBottom);
    HDC hdc = buf.dc;
    FillRect(hdc, &strip, (HBRUSH)GetStockObject(WHITE_BRUSH));
    int count = TabCtrl_GetItemCount(h);
    int sel = TabCtrl_GetCurSel(h);
    for (int i = 0; i < count; ++i) {
        RECT ir;
        if (!TabCtrl_GetItemRect(h, i, &ir)) continue;
        DRAWITEMSTRUCT dis = {};
        dis.CtlType = ODT_TAB;
        dis.itemID = (UINT)i;
        dis.itemState = (i == sel) ? ODS_SELECTED : 0;
        dis.hwndItem = h;
        dis.hDC = hdc;
        dis.rcItem = ir;
        DrawTab(dis);
    }
    // 스트립 하단 헤어라인 구분선
    HPEN pn = CreatePen(PS_SOLID, 1, kBorder);
    HPEN op = (HPEN)SelectObject(hdc, pn);
    MoveToEx(hdc, rc.left, stripBottom - 1, nullptr);
    LineTo(hdc, rc.right, stripBottom - 1);
    SelectObject(hdc, op);
    DeleteObject(pn);
    RECT flush = ps.rcPaint;
    if (flush.bottom > stripBottom) flush.bottom = stripBottom;
    if (flush.bottom > flush.top) buf.Flush(flush);
    EndPaint(h, &ps);
}

LRESULT CALLBACK SubclassProc(HWND h, UINT msg, WPARAM wParam, LPARAM lParam,
                              UINT_PTR /*id*/, DWORD_PTR ref) {
    Kind kind = (Kind)ref;
    switch (msg) {
        case WM_NCDESTROY:
            RemovePropW(h, kHoverProp);
            RemovePropW(h, kHoverTabProp);
            RemovePropW(h, kAppliedProp);
            RemoveWindowSubclass(h, SubclassProc, kSubclassId);
            break;
        case WM_MOUSEMOVE: {
            if (kind == Kind::Button) {
                if (!GetPropW(h, kHoverProp)) {
                    SetPropW(h, kHoverProp, (HANDLE)1);
                    TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, h, 0 };
                    TrackMouseEvent(&tme);
                    InvalidateRect(h, nullptr, FALSE);
                }
            } else if (kind == Kind::Tab) {
                // 호버 탭이 바뀔 때 그 탭 사각형만 무효화한다 (전체 무효화 금지).
                TCHITTESTINFO ht = {};
                ht.pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
                int idx = TabCtrl_HitTest(h, &ht);
                int prev = (int)(INT_PTR)GetPropW(h, kHoverTabProp) - 1;
                if (idx != prev) {
                    SetPropW(h, kHoverTabProp, (HANDLE)(INT_PTR)(idx + 1));
                    if (!GetPropW(h, kHoverProp)) {
                        SetPropW(h, kHoverProp, (HANDLE)1);
                        TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, h, 0 };
                        TrackMouseEvent(&tme);
                    }
                    RECT ir;
                    if (prev >= 0 && TabCtrl_GetItemRect(h, prev, &ir)) InvalidateRect(h, &ir, FALSE);
                    if (idx >= 0 && TabCtrl_GetItemRect(h, idx, &ir)) InvalidateRect(h, &ir, FALSE);
                }
            }
            break;
        }
        case WM_MOUSELEAVE:
            if (kind == Kind::Tab) {
                int prev = (int)(INT_PTR)GetPropW(h, kHoverTabProp) - 1;
                RemovePropW(h, kHoverTabProp);
                RemovePropW(h, kHoverProp);
                RECT ir;
                if (prev >= 0 && TabCtrl_GetItemRect(h, prev, &ir)) InvalidateRect(h, &ir, FALSE);
            } else if (GetPropW(h, kHoverProp)) {
                RemovePropW(h, kHoverProp);
                InvalidateRect(h, nullptr, FALSE);
            }
            break;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
            if (kind == Kind::Button) InvalidateRect(h, nullptr, FALSE);
            break;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            if (kind == Kind::Field) {
                if (IsBigField(h)) InvalidateParentRing(h); // 테두리는 부모가 그림
                else InvalidateRect(h, nullptr, FALSE);
            }
            break;
        case WM_CHAR:
            // ES_MULTILINE 검색창이지만 단일행 동작 유지: Enter로 줄바꿈 금지
            if (kind == Kind::Field && ClassName(h) == L"Edit" &&
                (wParam == L'\r' || wParam == L'\n')) return 0;
            break;
        case WM_PASTE:
            if (kind == Kind::Field && ClassName(h) == L"Edit") {
                // 붙여넣은 CR/LF를 제거해 한 줄로 넣는다.
                if (OpenClipboard(h)) {
                    HANDLE data = GetClipboardData(CF_UNICODETEXT);
                    if (data) {
                        const wchar_t* text = (const wchar_t*)GlobalLock(data);
                        if (text) {
                            std::wstring clean;
                            for (const wchar_t* p = text; *p; ++p)
                                if (*p != L'\r' && *p != L'\n') clean += *p;
                            GlobalUnlock(data);
                            SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)clean.c_str());
                        }
                    }
                    CloseClipboard();
                }
                return 0;
            }
            break;
        case WM_SETFONT:
            if (kind == Kind::Field && ClassName(h) == L"Edit") {
                LRESULT r = DefSubclassProc(h, msg, wParam, lParam);
                CenterEditText(h);
                return r;
            }
            break;
        case WM_SIZE:
            if (kind == Kind::Field && ClassName(h) == L"Edit") {
                LRESULT r = DefSubclassProc(h, msg, wParam, lParam);
                CenterEditText(h); // 높이가 바뀌면 중심 다시 계산
                return r;
            }
            if (kind == Kind::Field && IsBigField(h)) {
                LRESULT r = DefSubclassProc(h, msg, wParam, lParam);
                UpdateFieldRegion(h);
                InvalidateParentRing(h);
                return r;
            }
            break;
        case WM_ERASEBKGND:
            // 배경 지우기를 막는다. 페인트가 더블 버퍼로 완성본을 한 번에 복사하므로
            // 지운 중간 단계가 보이지 않아 깜빡임이 없다.
            if (kind == Kind::Tab || kind == Kind::GroupBox || kind == Kind::Header ||
                kind == Kind::Progress ||
                (kind == Kind::Field && IsBigField(h))) {
                return 1;
            }
            break;
        case WM_PAINT:
            if (kind == Kind::GroupBox) { PaintGroupBox(h); return 0; }
            if (kind == Kind::Progress) { PaintProgress(h); return 0; }
            if (kind == Kind::Header)   { PaintHeader(h); return 0; }
            if (kind == Kind::Tab)      { PaintTabStrip(h); return 0; }
            if (kind == Kind::Field) {
                LRESULT r = DefSubclassProc(h, msg, wParam, lParam);
                PaintFieldOverlay(h);
                return r;
            }
            break;
        case WM_NCPAINT:
            // 테두리를 제거했으므로 비클라이언트 테두리가 다시 그려지지 않게 막는다.
            if (kind == Kind::Field || kind == Kind::Progress || kind == Kind::Tab) return 0;
            break;
    }
    return DefSubclassProc(h, msg, wParam, lParam);
}

void Subclass(HWND h, Kind kind) {
    if (GetPropW(h, kAppliedProp)) return;
    SetPropW(h, kAppliedProp, (HANDLE)1);
    SetWindowSubclass(h, SubclassProc, kSubclassId, (DWORD_PTR)kind);
}

void StripBorder(HWND h) {
    LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE);
    LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    style &= ~WS_BORDER;
    ex &= ~WS_EX_CLIENTEDGE;
    SetWindowLongPtrW(h, GWL_STYLE, style);
    SetWindowLongPtrW(h, GWL_EXSTYLE, ex);
    SetWindowPos(h, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
}

void ApplyControl(HWND h) {
    std::wstring cls = ClassName(h);
    int id = GetDlgCtrlID(h);
    // 형제 컨트롤 영역을 침범해 그리지 않게 한다 (그룹박스/탭이 아래 컨트롤을 지우는 깜빡임 방지).
    LONG_PTR style0 = GetWindowLongPtrW(h, GWL_STYLE);
    if (!(style0 & WS_CLIPSIBLINGS))
        SetWindowLongPtrW(h, GWL_STYLE, style0 | WS_CLIPSIBLINGS);

    if (cls == L"Button") {
        LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE);
        DWORD type = (DWORD)(style & BS_TYPEMASK);
        if (type == BS_GROUPBOX) {
            Subclass(h, Kind::GroupBox);
        } else if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON ||
                   type == BS_OWNERDRAW) {
            // 체크박스/라디오는 네이티브 테마 그대로 (흰 배경 위에 정상 표시)
            // BS_DEFPUSHBUTTON을 오너드로우로 바꾸면 다이얼로그 기본 버튼(Enter)이
            // 사라지므로 ID를 부모에 기록해 DM_GETDEFID로 되살린다.
            if (type == BS_DEFPUSHBUTTON && GetParent(h))
                SetPropW(GetParent(h), kDefIdProp, (HANDLE)(INT_PTR)id);
            SetWindowLongPtrW(h, GWL_STYLE, (style & ~BS_TYPEMASK) | BS_OWNERDRAW);
            Subclass(h, Kind::Button);
        }
        return;
    }
    if (cls == L"Edit") {
        StripBorder(h); // EDITTEXT가 자동 추가한 WS_BORDER 제거 (모서리 잘림 원인)
        SendMessageW(h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM((int)Scale(h, 9.0f), (int)Scale(h, 9.0f)));
        CenterEditText(h); // 글자 세로 가운데 (플레이스홀더는 오버레이가 직접 그림)
        Subclass(h, Kind::Field);
        return;
    }
    if (cls == L"ComboBox") {
        StripBorder(h);
        Subclass(h, Kind::Field);
        return;
    }
    if (cls == L"SysListView32") {
        StripBorder(h);
        ListView_SetBkColor(h, kBg);
        ListView_SetTextBkColor(h, kBg);
        ListView_SetTextColor(h, kText);
        DWORD ex = ListView_GetExtendedListViewStyle(h);
        ex &= ~LVS_EX_GRIDLINES;
        ex |= LVS_EX_DOUBLEBUFFER | LVS_EX_FULLROWSELECT;
        ListView_SetExtendedListViewStyle(h, ex);
        Subclass(h, Kind::Field);
        UpdateFieldRegion(h);
        HWND header = ListView_GetHeader(h);
        if (header) {
            SetWindowTheme(header, L"", L"");
            Subclass(header, Kind::Header);
        }
        return;
    }
    if (cls == L"SysTreeView32") {
        StripBorder(h);
        TreeView_SetBkColor(h, kBg);
        TreeView_SetTextColor(h, kText);
        TreeView_SetLineColor(h, kBorder);
        TreeView_SetExtendedStyle(h, TVS_EX_DOUBLEBUFFER, TVS_EX_DOUBLEBUFFER); // 원래 더블 버퍼링 보호 유지
        Subclass(h, Kind::Field);
        UpdateFieldRegion(h);
        return;
    }
    if (cls == L"ListBox") {
        StripBorder(h);
        Subclass(h, Kind::Field);
        UpdateFieldRegion(h);
        return;
    }
    if (cls == L"msctls_progress32") {
        SetWindowTheme(h, L"", L"");
        StripBorder(h);
        SendMessageW(h, PBM_SETBARCOLOR, 0, (LPARAM)kAccent);
        SendMessageW(h, PBM_SETBKCOLOR, 0, (LPARAM)kTrack);
        Subclass(h, Kind::Progress);
        return;
    }
    if (cls == L"SysTabControl32") {
        LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE);
        // 페이지(자식 다이얼로그) 영역은 탭 컨트롤이 그리지 않게 클리핑한다.
        // TCS_FOCUSNEVER 금지: 키보드 포커스 표시 유지
        SetWindowLongPtrW(h, GWL_STYLE, style | TCS_OWNERDRAWFIXED | WS_CLIPCHILDREN);
        SetWindowTheme(h, L"", L"");
        SendMessageW(h, TCM_SETPADDING, 0,
                     MAKELPARAM((int)Scale(h, 13.0f), (int)Scale(h, 7.0f)));
        static HFONT tabFont = nullptr;
        if (!tabFont) tabFont = MakeFont(h, 9, FW_SEMIBOLD);
        SendMessageW(h, WM_SETFONT, (WPARAM)tabFont, TRUE);
        Subclass(h, Kind::Tab);
        return;
    }
}

BOOL CALLBACK CollectChild(HWND h, LPARAM lp) {
    ((std::vector<HWND>*)lp)->push_back(h);
    return TRUE;
}

void DrawButton(const DRAWITEMSTRUCT& dis) {
    HWND h = dis.hwndItem;
    RECT rc = dis.rcItem;
    DoubleBuffer buf(dis.hDC, rc.right, rc.bottom);
    HDC hdc = buf.dc;
    FillRect(hdc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
    int id = (int)dis.CtlID;
    bool primary = IsPrimaryButton(id);
    bool danger = IsDangerButton(id);
    bool disabled = (dis.itemState & ODS_DISABLED) != 0;
    bool pressed = (dis.itemState & ODS_SELECTED) != 0;
    bool focused = (dis.itemState & ODS_FOCUS) != 0;
    bool hover = GetPropW(h, kHoverProp) != nullptr;

    float radius = Scale(h, 8.0f);
    if (radius > (rc.bottom - rc.top) / 2.0f) radius = (rc.bottom - rc.top) / 2.0f;
    Graphics* g = MakeGraphics(hdc);
    GraphicsPath path;
    AddRoundRect(path, InsetHalf(rc), radius);

    COLORREF textColor = kText;
    if (disabled) {
        SolidBrush b(C(kTrack));
        g->FillPath(&b, &path);
        textColor = kDisabled;
    } else if (primary) {
        Color top = pressed ? C(RGB(0x24, 0x66, 0xD8)) : (hover ? C(RGB(0x3A, 0x82, 0xF6)) : C(RGB(0x2D, 0x75, 0xF0)));
        Color bot = pressed ? C(RGB(0x2D, 0x75, 0xF0)) : (hover ? C(RGB(0x4A, 0x8E, 0xF8)) : C(RGB(0x3A, 0x82, 0xF6)));
        LinearGradientBrush grad(PointF((REAL)rc.left, (REAL)rc.top),
                                 PointF((REAL)rc.left, (REAL)rc.bottom), top, bot);
        g->FillPath(&grad, &path);
        textColor = RGB(0xFF, 0xFF, 0xFF);
    } else if (danger) {
        SolidBrush b(C(pressed ? RGB(0xFF, 0xE3, 0xE3) : (hover ? RGB(0xFF, 0xEA, 0xEA) : RGB(0xFF, 0xF5, 0xF5))));
        g->FillPath(&b, &path);
        Pen pen(C(RGB(0xF0, 0xC9, 0xC9)), 1.1f);
        g->DrawPath(&pen, &path);
        textColor = kDanger;
    } else {
        SolidBrush b(C(pressed ? kTrack : (hover ? RGB(0xF6, 0xF8, 0xFB) : kBg)));
        g->FillPath(&b, &path);
        Pen pen(C(hover ? RGB(0xC9, 0xD2, 0xE0) : kBorder), 1.1f);
        g->DrawPath(&pen, &path);
    }
    if (focused && !disabled) {
        GraphicsPath inner;
        AddRoundRect(inner, InsetHalf(rc, Scale(h, 2.5f)), radius > 3 ? radius - 2.5f : radius);
        Pen pen(C(primary ? kBg : kAccent, 110), 1.2f);
        g->DrawPath(&pen, &inner);
    }
    delete g;

    std::wstring text = WindowText(h);
    HFONT font = MakeFont(h, 9, primary ? FW_SEMIBOLD : FW_NORMAL);
    HFONT old = (HFONT)SelectObject(hdc, font);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, textColor);
    DrawTextW(hdc, text.c_str(), -1, &rc,
              DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
    SelectObject(hdc, old);
    DeleteObject(font);
    buf.Flush(rc);
}

void DrawTab(const DRAWITEMSTRUCT& dis) {
    // 현대적인 언더라인 탭: 흰 배경 + 텍스트, 선택 탭은 진한 글자 + 파란 밑줄 바.
    HWND h = dis.hwndItem;
    RECT rc = dis.rcItem;
    DoubleBuffer buf(dis.hDC, rc.right, rc.bottom);
    HDC hdc = buf.dc;
    FillRect(hdc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
    bool selected = (dis.itemState & ODS_SELECTED) != 0;
    bool hover = ((int)(INT_PTR)GetPropW(h, kHoverTabProp) - 1) == (int)dis.itemID;
    wchar_t bufText[64] = {0};
    TCITEMW item = {0};
    item.mask = TCIF_TEXT;
    item.pszText = bufText;
    item.cchTextMax = 64;
    TabCtrl_GetItem(h, dis.itemID, &item);

    Graphics* g = MakeGraphics(hdc);
    if (hover && !selected) {
        RECT hov = rc;
        hov.left += 3; hov.right -= 3; hov.top += 3; hov.bottom -= 5;
        float radius = Scale(h, 7.0f);
        GraphicsPath path;
        AddRoundRect(path, InsetHalf(hov), radius);
        SolidBrush b(C(RGB(0xF2, 0xF5, 0xF9)));
        g->FillPath(&b, &path);
    }
    if (selected) {
        // 선택 밑줄 바: 탭 너비에서 좌우 여백을 뺀 둥근 바
        int barH = (int)Scale(h, 3.0f);
        if (barH < 2) barH = 2;
        RECT bar = { rc.left + (int)Scale(h, 12.0f), rc.bottom - barH - 1,
                     rc.right - (int)Scale(h, 12.0f), rc.bottom - 1 };
        if (bar.right > bar.left) {
            GraphicsPath path;
            AddRoundRect(path, InsetHalf(bar), barH / 2.0f);
            SolidBrush b(C(kAccent));
            g->FillPath(&b, &path);
        }
    }
    delete g;

    HFONT font = MakeFont(h, 9, selected ? FW_SEMIBOLD : FW_NORMAL);
    HFONT old = (HFONT)SelectObject(hdc, font);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, selected ? kText : (hover ? kText : kSubText));
    RECT tr = rc;
    tr.bottom -= 3; // 밑줄 바 공간만큼 글자를 위로
    DrawTextW(hdc, bufText, -1, &tr, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
    if (selected && GetFocus() == h) { // 키보드 포커스 표시 (기존 동작 유지)
        RECT fr = { rc.left + 4, rc.top + 3, rc.right - 4, rc.bottom - 6 };
        DrawFocusRect(hdc, &fr);
    }
    SelectObject(hdc, old);
    DeleteObject(font);
    buf.Flush(rc);
}

// 카드/리스트/주요 버튼 뒤 부드러운 그림자 (부모가 먼저 그림)
void PaintDialog(HWND hDlg) {
    PAINTSTRUCT ps;
    HDC target = BeginPaint(hDlg, &ps);
    RECT rc;
    GetClientRect(hDlg, &rc);
    DoubleBuffer buf(target, rc.right, rc.bottom);
    HDC hdc = buf.dc;
    FillRect(hdc, &ps.rcPaint, (HBRUSH)GetStockObject(WHITE_BRUSH));

    Graphics* g = MakeGraphics(hdc);
    g->SetClip(Rect(ps.rcPaint.left, ps.rcPaint.top,
                    ps.rcPaint.right - ps.rcPaint.left,
                    ps.rcPaint.bottom - ps.rcPaint.top));
    for (HWND child = GetWindow(hDlg, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (!IsWindowVisible(child)) continue;
        std::wstring cls = ClassName(child);
        bool card = false;
        bool bigField = IsBigField(child);
        if (bigField) card = true;
        if (cls == L"Button") {
            DWORD type = (DWORD)(GetWindowLongPtrW(child, GWL_STYLE) & BS_TYPEMASK);
            if (type == BS_GROUPBOX) card = true;
            if (type == BS_OWNERDRAW && IsPrimaryButton(GetDlgCtrlID(child))) card = true;
        }
        if (!card) continue;
        RECT cr;
        GetWindowRect(child, &cr);
        MapWindowPoints(HWND_DESKTOP, hDlg, (LPPOINT)&cr, 2);
        RECT shadow = cr;
        shadow.left += 3; shadow.right -= 3; shadow.top += 4; shadow.bottom += 2;
        GraphicsPath spath;
        AddRoundRect(spath, InsetHalf(shadow), Scale(hDlg, 10.0f));
        SolidBrush sb(C(kText, 10));
        g->FillPath(&sb, &spath);
        if (bigField) {
            // 둥근 테두리는 부모가 자식 바깥에서 그린다. 자식 창 영역이 둥글게
            // 클리핑돼 있어 안쪽 절반은 잘리고 바깥 절반만 남아 선이 된다.
            // 스크롤 영역 안에 선이 없어 잔상이 생기지 않는다.
            bool focused = (GetFocus() == child);
            GraphicsPath path;
            AddRoundRect(path, InsetHalf(cr), Scale(hDlg, 10.0f));
            Pen pen(C(focused ? kAccent : kBorder), focused ? 3.0f : 2.2f);
            g->DrawPath(&pen, &path);
        }
    }
    delete g;
    buf.Flush(ps.rcPaint);
    EndPaint(hDlg, &ps);
}

} // namespace

namespace ClearMaxTheme {

void Apply(HWND hDlg) {
    if (!hDlg) return;
    EnsureGdiPlus();
    LONG_PTR style = GetWindowLongPtrW(hDlg, GWL_STYLE);
    if (!(style & WS_CLIPCHILDREN))
        SetWindowLongPtrW(hDlg, GWL_STYLE, style | WS_CLIPCHILDREN);
    std::vector<HWND> children;
    EnumChildWindows(hDlg, CollectChild, (LPARAM)&children);
    for (HWND child : children) ApplyControl(child);
    InvalidateRect(hDlg, nullptr, FALSE);
}

bool HandleMessage(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam, INT_PTR& result) {
    switch (message) {
        case WM_ERASEBKGND:
            // 지우지 않는다. WM_PAINT가 더블 버퍼로 완성본을 복사한다.
            result = TRUE;
            return true;
        case WM_PAINT:
            PaintDialog(hDlg);
            result = TRUE;
            return true;
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            HDC hdc = (HDC)wParam;
            HWND ctrl = (HWND)lParam;
            int id = ctrl ? GetDlgCtrlID(ctrl) : 0;
            bool secondary = (id == IDC_LBL_SHRED_STATUS || id == IDC_LBL_REC_STATUS ||
                              id == IDC_LBL_QUICK_STATUS || id == IDC_LBL_STANDALONE_STATUS ||
                              id == IDC_LBL_ANALYZER_PATH);
            SetTextColor(hdc, (ctrl && !IsWindowEnabled(ctrl)) ? kDisabled : (secondary ? kSubText : kText));
            SetBkColor(hdc, kBg);
            result = (INT_PTR)GetStockObject(WHITE_BRUSH);
            return true;
        }
        case DM_GETDEFID: {
            INT_PTR defId = (INT_PTR)GetPropW(hDlg, kDefIdProp);
            if (defId) { result = MAKELONG((WORD)defId, DC_HASDEFID); return true; }
            return false;
        }
        case DM_SETDEFID:
            SetPropW(hDlg, kDefIdProp, (HANDLE)(INT_PTR)wParam);
            result = TRUE;
            return true;
        case WM_DRAWITEM: {
            const DRAWITEMSTRUCT* dis = (const DRAWITEMSTRUCT*)lParam;
            if (!dis) return false;
            EnsureGdiPlus();
            if (dis->CtlType == ODT_TAB) { DrawTab(*dis); result = TRUE; return true; }
            if (dis->CtlType == ODT_BUTTON) { DrawButton(*dis); result = TRUE; return true; }
            return false;
        }
        default:
            return false;
    }
}

} // namespace ClearMaxTheme

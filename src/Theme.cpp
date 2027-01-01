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
const wchar_t* kAppliedProp = L"CMThemeApplied";

// ---- 필드(입력/콤보/리스트/트리) 둥근 테두리 오버레이 ----
// EDITTEXT 매크로는 WS_BORDER를 자동 추가하므로 Apply에서 먼저 제거한다.
// 내부 입력 창이 사각으로 그려도, 테두리는 0.5px 안쪽 정렬로 그 위에 그리고
// 모서리 바깥은 흰색으로 지워 잘림/덮임이 없게 한다.
void PaintFieldOverlay(HWND h) {
    RECT rc;
    GetClientRect(h, &rc);
    if (rc.right <= 2 || rc.bottom <= 2) return;
    std::wstring cls = ClassName(h);
    bool big = (cls == L"SysListView32" || cls == L"SysTreeView32" || cls == L"ListBox");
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
    ReleaseDC(h, hdc);
}

void PaintProgress(HWND h) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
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
    EndPaint(h, &ps);
}

void PaintGroupBox(HWND h) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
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
    EndPaint(h, &ps);
}

void PaintHeader(HWND h) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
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
        tr.right -= (int)Scale(h, 14.0f);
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
    EndPaint(h, &ps);
}

void DrawTab(const DRAWITEMSTRUCT& dis);

void PaintTabStrip(HWND h) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    FillRect(hdc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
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
    EndPaint(h, &ps);
}

LRESULT CALLBACK SubclassProc(HWND h, UINT msg, WPARAM wParam, LPARAM lParam,
                              UINT_PTR /*id*/, DWORD_PTR ref) {
    Kind kind = (Kind)ref;
    switch (msg) {
        case WM_NCDESTROY:
            RemovePropW(h, kHoverProp);
            RemovePropW(h, kAppliedProp);
            RemoveWindowSubclass(h, SubclassProc, kSubclassId);
            break;
        case WM_MOUSEMOVE: {
            if (kind == Kind::Button || kind == Kind::Tab) {
                if (!GetPropW(h, kHoverProp)) {
                    SetPropW(h, kHoverProp, (HANDLE)1);
                    TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, h, 0 };
                    TrackMouseEvent(&tme);
                    InvalidateRect(h, nullptr, FALSE);
                }
            }
            break;
        }
        case WM_MOUSELEAVE:
            if (GetPropW(h, kHoverProp)) {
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
            if (kind == Kind::Field) InvalidateRect(h, nullptr, FALSE);
            break;
        case WM_ERASEBKGND:
            if (kind == Kind::Tab || kind == Kind::GroupBox || kind == Kind::Header ||
                kind == Kind::Progress) {
                RECT rc;
                GetClientRect(h, &rc);
                FillRect((HDC)wParam, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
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

    if (cls == L"Button") {
        LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE);
        DWORD type = (DWORD)(style & BS_TYPEMASK);
        if (type == BS_GROUPBOX) {
            Subclass(h, Kind::GroupBox);
        } else if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON ||
                   type == BS_OWNERDRAW) {
            // 체크박스/라디오는 네이티브 테마 그대로 (흰 배경 위에 정상 표시)
            SetWindowLongPtrW(h, GWL_STYLE, (style & ~BS_TYPEMASK) | BS_OWNERDRAW);
            Subclass(h, Kind::Button);
        }
        return;
    }
    if (cls == L"Edit") {
        StripBorder(h); // EDITTEXT가 자동 추가한 WS_BORDER 제거 (모서리 잘림 원인)
        SendMessageW(h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM((int)Scale(h, 9.0f), (int)Scale(h, 9.0f)));
        if (id == IDC_EDIT_PROG_SEARCH || id == IDC_EDIT_REC_SEARCH)
            SendMessageW(h, EM_SETCUEBANNER, TRUE, (LPARAM)L"검색");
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
        Subclass(h, Kind::Field);
        return;
    }
    if (cls == L"ListBox") {
        StripBorder(h);
        Subclass(h, Kind::Field);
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
        SetWindowLongPtrW(h, GWL_STYLE, style | TCS_OWNERDRAWFIXED | TCS_FOCUSNEVER);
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
    HDC hdc = dis.hDC;
    RECT rc = dis.rcItem;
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
}

void DrawTab(const DRAWITEMSTRUCT& dis) {
    HWND h = dis.hwndItem;
    HDC hdc = dis.hDC;
    RECT rc = dis.rcItem;
    FillRect(hdc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
    bool selected = (dis.itemState & ODS_SELECTED) != 0;
    wchar_t buf[64] = {0};
    TCITEMW item = {0};
    item.mask = TCIF_TEXT;
    item.pszText = buf;
    item.cchTextMax = 64;
    TabCtrl_GetItem(h, dis.itemID, &item);

    RECT pill = rc;
    pill.left += 2; pill.right -= 2; pill.top += 3; pill.bottom -= 3;
    float radius = Scale(h, 8.0f);
    if (radius > (pill.bottom - pill.top) / 2.0f) radius = (pill.bottom - pill.top) / 2.0f;
    Graphics* g = MakeGraphics(hdc);
    GraphicsPath path;
    AddRoundRect(path, InsetHalf(pill), radius);
    if (selected) {
        LinearGradientBrush grad(PointF((REAL)pill.left, (REAL)pill.top),
                                 PointF((REAL)pill.left, (REAL)pill.bottom),
                                 C(RGB(0x2D, 0x75, 0xF0)), C(RGB(0x3A, 0x82, 0xF6)));
        g->FillPath(&grad, &path);
    } else {
        SolidBrush b(C(kTrack));
        g->FillPath(&b, &path);
    }
    delete g;

    HFONT font = MakeFont(h, 9, FW_SEMIBOLD);
    HFONT old = (HFONT)SelectObject(hdc, font);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, selected ? RGB(0xFF, 0xFF, 0xFF) : kSubText);
    DrawTextW(hdc, buf, -1, &pill, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
    SelectObject(hdc, old);
    DeleteObject(font);
}

// 카드/리스트/주요 버튼 뒤 부드러운 그림자 (부모가 먼저 그림)
void PaintDialog(HWND hDlg) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hDlg, &ps);
    RECT rc;
    GetClientRect(hDlg, &rc);
    FillRect(hdc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));

    Graphics* g = MakeGraphics(hdc);
    for (HWND child = GetWindow(hDlg, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (!IsWindowVisible(child)) continue;
        std::wstring cls = ClassName(child);
        bool card = false;
        if (cls == L"SysListView32" || cls == L"SysTreeView32" || cls == L"ListBox") card = true;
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
        shadow.left += 2; shadow.right -= 2; shadow.top += 3; shadow.bottom += 3;
        GraphicsPath path;
        AddRoundRect(path, InsetHalf(shadow), Scale(hDlg, 10.0f));
        SolidBrush b(C(kText, 18));
        g->FillPath(&b, &path);
    }
    delete g;
    EndPaint(hDlg, &ps);
}

} // namespace

namespace ClearMaxTheme {

void Apply(HWND hDlg) {
    if (!hDlg) return;
    EnsureGdiPlus();
    std::vector<HWND> children;
    EnumChildWindows(hDlg, CollectChild, (LPARAM)&children);
    for (HWND child : children) ApplyControl(child);
    InvalidateRect(hDlg, nullptr, TRUE);
}

bool HandleMessage(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam, INT_PTR& result) {
    switch (message) {
        case WM_ERASEBKGND: {
            RECT rc;
            GetClientRect(hDlg, &rc);
            FillRect((HDC)wParam, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
            result = TRUE;
            return true;
        }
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
            SetTextColor(hdc, secondary ? kSubText : kText);
            SetBkColor(hdc, kBg);
            result = (INT_PTR)GetStockObject(WHITE_BRUSH);
            return true;
        }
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

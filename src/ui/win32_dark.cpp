#include "ui/win32_dark.hpp"

#include "ui/i18n.hpp"

#include <commctrl.h>
#include <uxtheme.h>

#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <string>
#include <vector>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "uxtheme.lib")

namespace omsi::ui::dark {
namespace {

// (theme.hpp palette)
constexpr COLORREF kCrust = RGB(0x14, 0x11, 0x0F);
constexpr COLORREF kBg = RGB(0x21, 0x1D, 0x19);      // base
constexpr COLORREF kPanel = RGB(0x2A, 0x25, 0x20);   // surface
constexpr COLORREF kPanelHi = RGB(0x35, 0x2E, 0x28); // surface_hi
constexpr COLORREF kLine = RGB(0x3E, 0x36, 0x2E);
constexpr COLORREF kText = RGB(0xED, 0xE4, 0xD8);
constexpr COLORREF kAccent = RGB(0xD8, 0xA6, 0x57);
constexpr COLORREF kAccentHi = RGB(0xE6, 0xB9, 0x6E);

// Dynamic load so we do not add a dwmapi.lib link dependency.
HRESULT dwm_attr(HWND hwnd, DWORD attr, const void* v, DWORD size) {
    using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static const Fn fn = [] {
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        return dwm ? reinterpret_cast<Fn>(GetProcAddress(dwm, "DwmSetWindowAttribute")) : nullptr;
    }();
    return fn ? fn(hwnd, attr, v, size) : E_NOTIMPL;
}

// One control of a native dialog: the dark variant of its theme where Windows has one, the classic drawing (which
// takes our colours) where the themed one ignores them.
void theme_child(HWND h) {
    wchar_t c[64]{};
    GetClassNameW(h, c, 63);
    const LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE);
    if (_wcsicmp(c, L"Button") == 0) {
        const LONG_PTR t = style & BS_TYPEMASK;
        if (t == BS_PUSHBUTTON || t == BS_DEFPUSHBUTTON) SetWindowTheme(h, L"DarkMode_Explorer", nullptr);
        else if (t != BS_OWNERDRAW) SetWindowTheme(h, L"", L"");
    } else if (_wcsicmp(c, L"Edit") == 0) {
        SetWindowTheme(h, (style & WS_VSCROLL) ? L"DarkMode_Explorer" : L"DarkMode_CFD", nullptr);
    } else if (_wcsicmp(c, L"ComboBox") == 0) {
        SetWindowTheme(h, L"DarkMode_CFD", nullptr);
    } else if (_wcsicmp(c, L"ListBox") == 0 || _wcsicmp(c, L"ScrollBar") == 0) {
        SetWindowTheme(h, L"DarkMode_Explorer", nullptr);
    } else if (_wcsicmp(c, WC_TREEVIEWW) == 0) {
        SetWindowTheme(h, L"DarkMode_Explorer", nullptr);
        TreeView_SetBkColor(h, kPanel);
        TreeView_SetTextColor(h, kText);
    } else if (_wcsicmp(c, WC_LISTVIEWW) == 0) {
        SetWindowTheme(h, L"DarkMode_Explorer", nullptr);
        ListView_SetBkColor(h, kPanel);
        ListView_SetTextBkColor(h, kPanel);
        ListView_SetTextColor(h, kText);
    } else if (_wcsicmp(c, WC_HEADERW) == 0) {
        SetWindowTheme(h, L"DarkMode_ItemsView", nullptr);
    } else if (_wcsicmp(c, PROGRESS_CLASSW) == 0) {
        SetWindowTheme(h, L"", L"");
        SendMessageW(h, PBM_SETBARCOLOR, 0, static_cast<LPARAM>(kAccent));
        SendMessageW(h, PBM_SETBKCOLOR, 0, static_cast<LPARAM>(kPanel));
    }
}

LRESULT CALLBACK dialog_subclass(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    LRESULT out = 0;
    if (handle_ctlcolor(msg, wp, out)) return out;
    if (msg == WM_ERASEBKGND) {
        handle_erase(hwnd, wp, out);
        return out;
    }
    if (msg == WM_PARENTNOTIFY && LOWORD(wp) == WM_CREATE) theme_child(reinterpret_cast<HWND>(lp));
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, dialog_subclass, id);
    return DefSubclassProc(hwnd, msg, wp, lp);
}

// Every top-level window of the UI thread passes here just before it first shows.
LRESULT CALLBACK cbt_hook(int code, WPARAM wp, LPARAM lp) {
    if (code == HCBT_ACTIVATE) {
        const HWND h = reinterpret_cast<HWND>(wp);
        constexpr const wchar_t* kDone = L"FeditorDark";
        if (h && !GetPropW(h, kDone)) {
            SetPropW(h, kDone, reinterpret_cast<HANDLE>(static_cast<INT_PTR>(1)));
            apply(h);
            wchar_t c[64]{};
            GetClassNameW(h, c, 63);
            // our own Win32 dialogs; the Ultralight ones draw themselves
            if (std::wcsncmp(c, L"OmsiF4", 6) == 0 && std::wcsncmp(c, L"OmsiF4Ul", 8) != 0) {
                SetWindowSubclass(h, dialog_subclass, 0xFED1, 0);
                SetWindowTheme(h, L"DarkMode_Explorer", nullptr);
                EnumChildWindows(
                    h,
                    [](HWND ch, LPARAM) -> BOOL {
                        theme_child(ch);
                        return TRUE;
                    },
                    0);
            }
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

// ---- message box ----

struct MsgButton {
    int id = 0;
    std::wstring text;
    RECT rc{};
};

struct MsgState {
    std::wstring text;
    std::vector<MsgButton> buttons;
    int def = 0, hot = -1, down = -1;
    int esc_id = 0; // 0: must be answered (MB_YESNO)
    int result = 0;
    bool done = false;
    UINT icon = 0;
    float k = 1.f;
    HFONT font = nullptr, font_b = nullptr;
    RECT rc_text{};
    HWND edit = nullptr;
};

void round_rect(HDC dc, const RECT& r, int rad, COLORREF fill, COLORREF line) {
    HBRUSH b = CreateSolidBrush(fill);
    HPEN p = CreatePen(PS_SOLID, 1, line);
    const auto ob = SelectObject(dc, b);
    const auto op = SelectObject(dc, p);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, rad, rad);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    DeleteObject(p);
}

void msg_paint(HWND hwnd, MsgState& s) {
    PAINTSTRUCT ps{};
    HDC wdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    HDC dc = CreateCompatibleDC(wdc);
    HBITMAP bmp = CreateCompatibleBitmap(wdc, rc.right, rc.bottom);
    const auto obmp = SelectObject(dc, bmp);
    FillRect(dc, &rc, bg_brush());
    RECT foot = rc;
    foot.top = s.buttons.front().rc.top - static_cast<int>(14 * s.k);
    HBRUSH fb = CreateSolidBrush(kCrust);
    FillRect(dc, &foot, fb);
    DeleteObject(fb);
    SetBkMode(dc, TRANSPARENT);
    if (s.icon) { // a small disc with its sign
        const int d = static_cast<int>(34 * s.k), m = static_cast<int>(22 * s.k);
        const RECT ir{m, m, m + d, m + d};
        const COLORREF col = s.icon == MB_ICONERROR      ? RGB(0xD9, 0x73, 0x6B)
                             : s.icon == MB_ICONWARNING  ? RGB(0xE0, 0xB0, 0x60)
                             : s.icon == MB_ICONQUESTION ? kAccent
                                                         : RGB(0x86, 0xB5, 0xC9);
        round_rect(dc, ir, d, col, col);
        const auto of = SelectObject(dc, s.font_b);
        SetTextColor(dc, kCrust);
        RECT tr = ir;
        DrawTextW(dc, s.icon == MB_ICONQUESTION ? L"?" : s.icon == MB_ICONINFORMATION ? L"i" : L"!", 1, &tr,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, of);
    }
    const auto of = SelectObject(dc, s.font);
    if (!s.edit) {
        SetTextColor(dc, kText);
        RECT tr = s.rc_text;
        DrawTextW(dc, s.text.c_str(), -1, &tr, DT_WORDBREAK | DT_NOPREFIX | DT_EXPANDTABS);
    }
    for (int i = 0; i < static_cast<int>(s.buttons.size()); ++i) {
        const auto& b = s.buttons[static_cast<std::size_t>(i)];
        const bool def = i == s.def, hot = i == s.hot;
        const COLORREF fill = def ? (hot ? kAccentHi : kAccent) : (hot ? kPanelHi : kPanel);
        round_rect(dc, b.rc, static_cast<int>(12 * s.k), fill, def ? fill : kLine);
        SetTextColor(dc, def ? kCrust : kText);
        RECT tr = b.rc;
        DrawTextW(dc, b.text.c_str(), -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(dc, of);
    BitBlt(wdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, obmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(hwnd, &ps);
}

int msg_hit(const MsgState& s, LPARAM lp) {
    const POINT p{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
    for (int i = 0; i < static_cast<int>(s.buttons.size()); ++i)
        if (PtInRect(&s.buttons[static_cast<std::size_t>(i)].rc, p)) return i;
    return -1;
}

LRESULT CALLBACK msg_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* s = reinterpret_cast<MsgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!s) return DefWindowProcW(hwnd, msg, wp, lp);
    auto finish = [&](int id) {
        s->result = id;
        s->done = true;
    };
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
        SetTextColor(reinterpret_cast<HDC>(wp), kText);
        SetBkColor(reinterpret_cast<HDC>(wp), kBg);
        return reinterpret_cast<LRESULT>(bg_brush());
    case WM_PAINT:
        msg_paint(hwnd, *s);
        return 0;
    case WM_MOUSEMOVE: {
        const int h = msg_hit(*s, lp);
        if (h != s->hot) {
            s->hot = h;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&t);
        return 0;
    }
    case WM_MOUSELEAVE:
        s->hot = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
        s->down = msg_hit(*s, lp);
        return 0;
    case WM_LBUTTONUP:
        if (const int h = msg_hit(*s, lp); h >= 0 && h == s->down) finish(s->buttons[static_cast<std::size_t>(h)].id);
        s->down = -1;
        return 0;
    case WM_KEYDOWN: {
        if (lp & (1 << 30)) return 0; // (a key held since before the box opened must not answer it)
        const int n = static_cast<int>(s->buttons.size());
        if (wp == VK_RETURN || wp == VK_SPACE) finish(s->buttons[static_cast<std::size_t>(s->def)].id);
        else if (wp == VK_ESCAPE && s->esc_id) finish(s->esc_id);
        else if (wp == VK_RIGHT || (wp == VK_TAB && GetKeyState(VK_SHIFT) >= 0)) s->def = (s->def + 1) % n;
        else if (wp == VK_LEFT || wp == VK_TAB) s->def = (s->def + n - 1) % n;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_CLOSE:
        if (s->esc_id) finish(s->esc_id);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

} // namespace

HBRUSH bg_brush() {
    static const HBRUSH b = CreateSolidBrush(kBg);
    return b;
}
HBRUSH panel_brush() {
    static const HBRUSH b = CreateSolidBrush(kPanel);
    return b;
}

void enable_process() {
    // uxtheme's dark mode for native controls, menus and the file dialogs (ordinals; Windows 10 1903 and later)
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW v{};
    v.dwOSVersionInfoSize = sizeof(v);
    if (HMODULE nt = GetModuleHandleW(L"ntdll.dll"))
        if (auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(nt, "RtlGetVersion"))) fn(&v);
    if (v.dwBuildNumber >= 18362) {
        if (HMODULE ux = LoadLibraryW(L"uxtheme.dll")) {
            using SetModeFn = int(WINAPI*)(int);
            using FlushFn = void(WINAPI*)();
            if (auto set_mode = reinterpret_cast<SetModeFn>(GetProcAddress(ux, MAKEINTRESOURCEA(135))))
                set_mode(2); // ForceDark: whatever theme Windows itself is in
            if (auto flush = reinterpret_cast<FlushFn>(GetProcAddress(ux, MAKEINTRESOURCEA(136)))) flush();
        }
    }
    // (a load longer than 5 s made Windows lay a white "not responding" copy over the window)
    DisableProcessWindowsGhosting();
    static HHOOK s_hook = nullptr;
    if (!s_hook) s_hook = SetWindowsHookExW(WH_CBT, cbt_hook, nullptr, GetCurrentThreadId());
}

void apply(HWND hwnd) {
    if (!hwnd) return;
    const BOOL on = TRUE;
    // DWMWA_USE_IMMERSIVE_DARK_MODE (19 before 20H1)
    if (FAILED(dwm_attr(hwnd, 20, &on, sizeof(on)))) dwm_attr(hwnd, 19, &on, sizeof(on));
    // Windows 11: border, title bar and its text in the editor's own colours (ignored elsewhere)
    dwm_attr(hwnd, 34, &kLine, sizeof(kLine));
    dwm_attr(hwnd, 35, &kCrust, sizeof(kCrust));
    dwm_attr(hwnd, 36, &kText, sizeof(kText));
    InvalidateRect(hwnd, nullptr, TRUE);
}

void round_corners(HWND hwnd) {
    const int round = 2; // DWMWCP_ROUND
    dwm_attr(hwnd, 33, &round, sizeof(round));
}

void cloak(HWND hwnd, bool on) {
    const BOOL v = on ? TRUE : FALSE;
    dwm_attr(hwnd, 13, &v, sizeof(v)); // DWMWA_CLOAK
}

void to_front(HWND hwnd) {
    if (!hwnd) return;
    static const bool s_automated = [] {
        for (const char* k : {"OMSI_UI_SCRIPT", "OMSI_PERF_DRIVE", "OMSI_SHOT_CAM", "OMSI_SHOT_TOUR", "OMSI_BENCH_FLY", "OMSI_TEST_SPAWN_BUS", "FEDITOR_EDIT_TEST"})
            if (const char* e = std::getenv(k); e && *e) return true;
        return false;
    }();
    if (!s_automated) {
        constexpr UINT f = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
        const bool topmost = (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, f);
        if (!topmost) SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, f); // (it stays over the rest, and others can cover it again)
    }
    SetForegroundWindow(hwnd);
}

void paint_now(HWND hwnd) {
    RECT r{};
    if (!hwnd || !GetClientRect(hwnd, &r)) return;
    if (HDC dc = GetDC(hwnd)) {
        FillRect(dc, &r, bg_brush());
        ReleaseDC(hwnd, dc);
    }
    GdiFlush();
}

void center(HWND hwnd) {
    if (!hwnd) return;
    RECT r{};
    GetWindowRect(hwnd, &r);
    const int w = r.right - r.left;
    const int h = r.bottom - r.top;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    if (!GetMonitorInfoW(mon, &mi)) return;
    const int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - w) / 2;
    const int y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - h) / 2;
    SetWindowPos(hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

int message_box(HWND owner, const wchar_t* text, const wchar_t* title, UINT type) {
    MsgState s{};
    s.text = text ? text : L"";
    s.icon = type & MB_ICONMASK;
    auto add = [&](int id, const wchar_t* lit) { s.buttons.push_back({id, i18n::tr_litw(lit), {}}); };
    const UINT kind = type & MB_TYPEMASK;
    if (kind == MB_OK || kind == MB_OKCANCEL) add(IDOK, L"Aceptar");
    else if (kind == MB_YESNO || kind == MB_YESNOCANCEL) {
        add(IDYES, L"Sí");
        add(IDNO, L"No");
    } else return MessageBoxW(owner, text, title, type); // (a kind the editor does not use)
    if (kind == MB_OKCANCEL || kind == MB_YESNOCANCEL) add(IDCANCEL, L"Cancelar");
    s.esc_id = kind == MB_OK ? IDOK : kind == MB_YESNO ? 0 : IDCANCEL;
    const UINT defb = type & MB_DEFMASK;
    s.def = (std::min)(defb == MB_DEFBUTTON2 ? 1 : defb == MB_DEFBUTTON3 ? 2 : 0, static_cast<int>(s.buttons.size()) - 1);

    static const wchar_t* kCls = L"FeditorDarkMsg";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = msg_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kCls;
    wc.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    wc.hbrBackground = bg_brush();
    RegisterClassExW(&wc); // (the second time it is there already)

    if (owner) owner = GetAncestor(owner, GA_ROOT);
    UINT dpi = owner ? GetDpiForWindow(owner) : GetDpiForSystem();
    if (!dpi) dpi = 96;
    s.k = static_cast<float>(dpi) / 96.f;
    auto px = [&](float v) { return static_cast<int>(v * s.k + 0.5f); };
    auto font = [&](float size, int weight) {
        return CreateFontW(-px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    };
    s.font = font(14.f, FW_NORMAL);
    s.font_b = font(20.f, FW_BOLD);

    // layout: icon, text (wrapped at 440), buttons to the right in a darker foot
    const int m = px(22), icon_w = s.icon ? px(50) : 0, foot_h = px(60);
    HDC sdc = GetDC(nullptr);
    const auto of = SelectObject(sdc, s.font);
    RECT tr{0, 0, px(440), 0};
    DrawTextW(sdc, s.text.c_str(), -1, &tr, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EXPANDTABS);
    int bw_sum = 0;
    std::vector<int> bw;
    for (const auto& b : s.buttons) {
        SIZE sz{};
        GetTextExtentPoint32W(sdc, b.text.c_str(), static_cast<int>(b.text.size()), &sz);
        bw.push_back((std::max)(px(92), static_cast<int>(sz.cx) + px(36)));
        bw_sum += bw.back() + px(10);
    }
    SelectObject(sdc, of);
    ReleaseDC(nullptr, sdc);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    POINT cur{};
    GetCursorPos(&cur);
    GetMonitorInfoW(owner ? MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST)
                          : MonitorFromPoint(cur, MONITOR_DEFAULTTOPRIMARY),
                    &mi);
    const int max_text_h = (mi.rcWork.bottom - mi.rcWork.top) * 6 / 10;
    const bool scroll = tr.bottom > max_text_h; // (release notes: a scrolling text)
    const int text_h = scroll ? max_text_h : (std::max)(static_cast<int>(tr.bottom), s.icon ? px(34) : 0);
    const int text_w = scroll ? px(440) : static_cast<int>(tr.right);
    const int cw = (std::max)(m * 2 + icon_w + text_w, m * 2 + bw_sum);
    const int ch = m + text_h + m + foot_h;
    s.rc_text = {m + icon_w, m, m + icon_w + text_w + px(2), m + text_h};
    if (s.icon && tr.bottom < px(34)) s.rc_text.top += (px(34) - tr.bottom) / 2; // one line: level with the icon
    int bx = cw - m;
    for (std::size_t i = s.buttons.size(); i-- > 0;) {
        s.buttons[i].rc = {bx - bw[i], ch - px(46), bx, ch - px(14)};
        bx -= bw[i] + px(10);
    }

    RECT wr{0, 0, cw, ch};
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    const DWORD ex = WS_EX_DLGMODALFRAME | ((type & MB_TOPMOST) ? WS_EX_TOPMOST : 0u);
    AdjustWindowRectExForDpi(&wr, style, FALSE, ex, dpi);
    RECT base = mi.rcWork;
    if (owner && IsWindowVisible(owner) && !IsIconic(owner)) GetWindowRect(owner, &base);
    const LONG ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    const LONG wx = (std::max)(mi.rcWork.left, (std::min)(mi.rcWork.right - ww, base.left + (base.right - base.left - ww) / 2));
    const LONG wy = (std::max)(mi.rcWork.top, (std::min)(mi.rcWork.bottom - wh, base.top + (base.bottom - base.top - wh) / 2));
    HWND hwnd = CreateWindowExW(ex, kCls, title ? title : L"Feditor", style, wx, wy, ww, wh, owner, nullptr,
                                wc.hInstance, nullptr);
    if (!hwnd) {
        DeleteObject(s.font);
        DeleteObject(s.font_b);
        return MessageBoxW(owner, text, title, type);
    }
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&s));
    if (!s.esc_id) EnableMenuItem(GetSystemMenu(hwnd, FALSE), SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);
    if (scroll) {
        std::wstring crlf;
        for (std::size_t i = 0; i < s.text.size(); ++i) {
            if (s.text[i] == L'\n' && (i == 0 || s.text[i - 1] != L'\r')) crlf += L'\r';
            crlf += s.text[i];
        }
        s.edit = CreateWindowExW(0, L"EDIT", crlf.c_str(),
                                 WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY, s.rc_text.left,
                                 s.rc_text.top, s.rc_text.right - s.rc_text.left, s.rc_text.bottom - s.rc_text.top,
                                 hwnd, nullptr, wc.hInstance, nullptr);
        SendMessageW(s.edit, WM_SETFONT, reinterpret_cast<WPARAM>(s.font), TRUE);
        SetWindowTheme(s.edit, L"DarkMode_Explorer", nullptr);
    }
    apply(hwnd);
    const bool owner_was_on = owner && IsWindowEnabled(owner);
    const HWND prev_focus = GetFocus();
    if (owner_was_on) EnableWindow(owner, FALSE);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    MSG msg{};
    while (!s.done) {
        const BOOL got = GetMessageW(&msg, nullptr, 0, 0);
        if (got <= 0) {
            if (got == 0) PostQuitMessage(static_cast<int>(msg.wParam)); // (for the loop outside)
            s.result = s.esc_id ? s.esc_id : IDNO;
            break;
        }
        // (keys go to the box even while the scrolling text has the focus)
        if (msg.message == WM_KEYDOWN && s.edit && msg.hwnd == s.edit &&
            (msg.wParam == VK_RETURN || msg.wParam == VK_ESCAPE || msg.wParam == VK_TAB))
            msg.hwnd = hwnd;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (owner_was_on) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    DestroyWindow(hwnd);
    if (prev_focus && IsWindow(prev_focus)) SetFocus(prev_focus);
    DeleteObject(s.font);
    DeleteObject(s.font_b);
    return s.result;
}

bool handle_ctlcolor(UINT msg, WPARAM wp, LRESULT& out) {
    HDC dc = reinterpret_cast<HDC>(wp);
    switch (msg) {
    case WM_CTLCOLORDLG:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        SetTextColor(dc, kText);
        SetBkColor(dc, kBg);
        out = reinterpret_cast<LRESULT>(bg_brush());
        return true;
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT:
        SetTextColor(dc, kText);
        SetBkColor(dc, kPanel);
        out = reinterpret_cast<LRESULT>(panel_brush());
        return true;
    default:
        return false;
    }
}

bool handle_erase(HWND hwnd, WPARAM wp, LRESULT& out) {
    HDC dc = reinterpret_cast<HDC>(wp);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    FillRect(dc, &rc, bg_brush());
    out = 1;
    return true;
}

} // namespace omsi::ui::dark

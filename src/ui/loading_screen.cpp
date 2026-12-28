#include "loading_screen.hpp"
#include "omsi/utf8_win32.hpp"
#include "ui/win32_dark.hpp"

#include <windows.h>
#include <objidl.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace Gdiplus {
using std::max;
using std::min;
} // namespace Gdiplus
#pragma warning(push)
#pragma warning(disable : 4458)
#include <gdiplus.h>
#pragma warning(pop)

#pragma comment(lib, "gdiplus.lib")

namespace omsi::ui {

struct LoadingCard {
    std::mutex mtx;
    std::wstring title, status;
    std::atomic<float> target{0.f};
    std::atomic<bool> closing{false};
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    // the card's own thread only
    float shown = 0.f, alpha = 0.f, phase = 0.f, k = 1.f;
    ULONGLONG last_tick = 0;
    LoadingCard() = default;
    LoadingCard(const LoadingCard&) = delete;
    LoadingCard& operator=(const LoadingCard&) = delete;
    ~LoadingCard() { CloseHandle(ready); }
};

namespace {

Gdiplus::Color col(std::uint32_t rgb, int a = 255) {
    return Gdiplus::Color(static_cast<BYTE>(a), static_cast<BYTE>(rgb >> 16), static_cast<BYTE>(rgb >> 8),
                          static_cast<BYTE>(rgb));
}

void pill(Gdiplus::GraphicsPath& p, float x, float y, float w, float h) {
    const float d = (std::min)(h, w);
    p.AddArc(x, y, d, d, 90.f, 180.f);
    p.AddArc(x + w - d, y, d, d, 270.f, 180.f);
    p.CloseFigure();
}

void paint(HWND hwnd, LoadingCard& c) {
    PAINTSTRUCT ps{};
    HDC wdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    std::wstring title, status;
    {
        std::lock_guard<std::mutex> lk(c.mtx);
        title = c.title;
        status = c.status;
    }
    HDC dc = CreateCompatibleDC(wdc);
    HBITMAP bmp = CreateCompatibleBitmap(wdc, rc.right, rc.bottom);
    const auto obmp = SelectObject(dc, bmp);
    {
        using namespace Gdiplus;
        Graphics g(dc);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        const float k = c.k, w = static_cast<float>(rc.right), h = static_cast<float>(rc.bottom);
        LinearGradientBrush bg(PointF(0.f, 0.f), PointF(0.f, h), col(0x26211C), col(0x1A1714));
        g.FillRectangle(&bg, 0.f, 0.f, w, h);
        const float m = 28.f * k;
        FontFamily fam(L"Segoe UI Semibold"), fam2(L"Segoe UI");
        Font f1(&fam, 21.f * k, FontStyleRegular, UnitPixel), f2(&fam2, 13.f * k, FontStyleRegular, UnitPixel);
        StringFormat one;
        one.SetFormatFlags(StringFormatFlagsNoWrap);
        one.SetTrimming(StringTrimmingEllipsisCharacter);
        // "Feditor - Cargando editor": the name, then what it is doing, softer
        std::wstring name = title, rest;
        if (const auto d = title.find(L'\x2014'); d != std::wstring::npos) {
            name = title.substr(0, d);
            rest = title.substr(d + 1);
            while (!name.empty() && name.back() == L' ') name.pop_back();
            while (!rest.empty() && rest.front() == L' ') rest.erase(rest.begin());
        }
        SolidBrush amber(col(0xD8A657)), text(col(0xEDE4D8)), muted(col(0xA89A8B));
        RectF nb;
        g.MeasureString(name.c_str(), -1, &f1, PointF(0.f, 0.f), &nb);
        g.DrawString(name.c_str(), -1, &f1, PointF(m - 4.f * k, 24.f * k), &amber);
        if (!rest.empty())
            g.DrawString(rest.c_str(), -1, &f2, PointF(m + nb.Width - 2.f * k, 32.5f * k), &muted);
        g.DrawString(status.c_str(), -1, &f2, RectF(m - 3.f * k, 66.f * k, w - 2.f * m, 20.f * k), &one, &text);
        // bar: a thin pill, filled in amber, with a slow light passing over it
        const float bx = m, by = 98.f * k, bw = w - 2.f * m, bh = 6.f * k;
        GraphicsPath track;
        pill(track, bx, by, bw, bh);
        SolidBrush tb(col(0x3E362E));
        g.FillPath(&tb, &track);
        const float fw = (std::max)(bw * (std::clamp)(c.shown, 0.f, 1.f), bh);
        GraphicsPath fill;
        pill(fill, bx, by, fw, bh);
        LinearGradientBrush fb(PointF(bx - 1.f, 0.f), PointF(bx + fw + 1.f, 0.f), col(0xC4943F), col(0xE6B96E));
        g.FillPath(&fb, &fill);
        g.SetClip(&fill);
        const float lw = 110.f * k;
        const float lx = bx - lw + (fw + lw) * c.phase;
        LinearGradientBrush lb(PointF(lx, 0.f), PointF(lx + lw, 0.f), col(0xFFF3DA, 0), col(0xFFF3DA, 0));
        const Color cs[3] = {col(0xFFF3DA, 0), col(0xFFF3DA, 120), col(0xFFF3DA, 0)};
        const REAL pos[3] = {0.f, 0.5f, 1.f};
        lb.SetInterpolationColors(cs, pos, 3);
        g.FillRectangle(&lb, lx + 1.f, by - 1.f, lw - 2.f, bh + 2.f);
        g.ResetClip();
    }
    BitBlt(wdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, obmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK card_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* c = reinterpret_cast<LoadingCard*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_CLOSE:
        return 0; // (the load goes on)
    case WM_NCHITTEST:
        return HTCAPTION; // (drag it from anywhere)
    case WM_PAINT:
        if (!c) break;
        paint(hwnd, *c);
        return 0;
    case WM_TIMER:
        if (c) {
            const ULONGLONG now = GetTickCount64();
            const float dt = (std::min)(0.1f, static_cast<float>(now - c->last_tick) / 1000.f);
            c->last_tick = now;
            const float goal = c->target.load();
            if (goal < c->shown - 0.2f) c->shown = goal; // (a new load)
            c->shown += (goal - c->shown) * (1.f - std::exp(-dt * 7.f));
            c->phase += dt / 1.6f;
            if (c->phase > 1.25f) c->phase = 0.f;
            const bool out = c->closing.load();
            const float a0 = c->alpha;
            c->alpha = (std::clamp)(c->alpha + (out ? -dt / 0.16f : dt / 0.14f), 0.f, 1.f);
            if (c->alpha != a0)
                SetLayeredWindowAttributes(hwnd, 0, static_cast<BYTE>(c->alpha * 255.f + 0.5f), LWA_ALPHA);
            if (out && c->alpha <= 0.f) {
                DestroyWindow(hwnd);
                return 0;
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void card_thread(const std::shared_ptr<LoadingCard>& card) {
    Gdiplus::GdiplusStartupInput gin;
    ULONG_PTR gtok = 0;
    const bool gdip = Gdiplus::GdiplusStartup(&gtok, &gin, nullptr) == Gdiplus::Ok;
    const wchar_t* cls = L"FeditorLoading";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = card_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = cls;
    wc.hbrBackground = dark::bg_brush();
    wc.hIcon = LoadIconW(wc.hInstance, L"GLFW_ICON");
    wc.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    RegisterClassExW(&wc); // (a later load finds it registered)

    card->k = static_cast<float>(GetDpiForSystem()) / 96.f;
    const int w = static_cast<int>(480.f * card->k), h = static_cast<int>(130.f * card->k);
    POINT cur{};
    GetCursorPos(&cur);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromPoint(cur, MONITOR_DEFAULTTOPRIMARY), &mi);
    std::wstring title;
    {
        std::lock_guard<std::mutex> lk(card->mtx);
        title = card->title;
    }
    HWND hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_APPWINDOW, cls, title.c_str(), WS_POPUP,
                                mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - w) / 2,
                                mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - h) / 2, w, h, nullptr, nullptr,
                                wc.hInstance, nullptr);
    if (hwnd) {
        card->last_tick = GetTickCount64();
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(card.get()));
        SetLayeredWindowAttributes(hwnd, 0, 0, LWA_ALPHA);
        dark::apply(hwnd);
        dark::round_corners(hwnd);
        SetTimer(hwnd, 1, 15, nullptr);
        ShowWindow(hwnd, SW_SHOW);
        dark::to_front(hwnd);
        UpdateWindow(hwnd);
    }
    SetEvent(card->ready);
    if (hwnd) {
        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (gdip) Gdiplus::GdiplusShutdown(gtok);
}

} // namespace

bool LoadingScreen::open(const wchar_t* title) {
    if (card_) {
        if (title) {
            std::lock_guard<std::mutex> lk(card_->mtx);
            card_->title = title;
        }
        pump_messages();
        return true;
    }
    card_ = std::make_shared<LoadingCard>();
    card_->title = title ? title : L"Feditor";
    std::thread([c = card_] { card_thread(c); }).detach();
    WaitForSingleObject(card_->ready, 1000);
    pump_messages();
    return true;
}

void LoadingScreen::update(float fraction, const std::string& status_utf8) {
    if (!card_) return;
    card_->target = (std::clamp)(fraction, 0.f, 1.f);
    {
        std::lock_guard<std::mutex> lk(card_->mtx);
        card_->status = omsi::utf8_to_wide(status_utf8);
    }
    pump_messages();
}

void LoadingScreen::close() {
    if (!card_) return;
    card_->closing = true; // (it fades out on its own thread)
    card_.reset();
}

void LoadingScreen::pump_messages() {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

} // namespace omsi::ui

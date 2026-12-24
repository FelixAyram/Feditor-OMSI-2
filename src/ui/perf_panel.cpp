#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi1_6.h>
#include <psapi.h>
#include <wrl/client.h>

#include "ui/perf_panel.hpp"
#include "gfx/dx12/fast_adapter.hpp"

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <vector>

#include "imgui.h"
#include "ui/i18n.hpp"
#include "ui/theme.hpp"

namespace omsi::ui {
namespace {

using Clock = std::chrono::steady_clock;

constexpr double kWindowS = 30.0;     // what the average, the lowest and the 1 % are of
constexpr std::size_t kGraph = 180;   // frames in the graph
constexpr std::size_t kRing = 1 << 14; // (30 s at 546 fps)

struct Sample {
    double t = 0.0;
    float ms = 0.f, cpu = 0.f, gpu = 0.f;
};

struct State {
    std::vector<Sample> ring = std::vector<Sample>(kRing);
    std::size_t head = 0, count = 0;
    Clock::time_point last{};
    double now = 0.0, next_sum = 0.0, next_facts = 0.0;
    // shown
    float fps = 0.f, avg = 0.f, lo = 0.f, hi = 0.f, low1 = 0.f, ms = 0.f, cpu_ms = 0.f, gpu_ms = 0.f, gpu_pct = 0.f, worst = 0.f;
    float cpu_pct = 0.f, own_pct = 0.f;
    std::uint64_t ram_mb = 0, pc_used_mb = 0, pc_mb = 0;
    PerfFacts facts;
    std::uint64_t idle0 = 0, all0 = 0, own0 = 0;
    std::vector<float> work;
};

std::uint64_t u64(const FILETIME& f) { return (static_cast<std::uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime; }

void read_pc(State& s) {
    FILETIME idle{}, kern{}, user{}, a{}, b{}, pk{}, pu{};
    if (GetSystemTimes(&idle, &kern, &user) && GetProcessTimes(GetCurrentProcess(), &a, &b, &pk, &pu)) {
        const std::uint64_t i = u64(idle), all = u64(kern) + u64(user), own = u64(pk) + u64(pu);
        if (s.all0 != 0 && all > s.all0) {
            const double d = static_cast<double>(all - s.all0);
            s.cpu_pct = static_cast<float>(std::clamp(100.0 * (1.0 - static_cast<double>(i - s.idle0) / d), 0.0, 100.0));
            s.own_pct = static_cast<float>(std::clamp(100.0 * static_cast<double>(own - s.own0) / d, 0.0, 100.0));
        }
        s.idle0 = i;
        s.all0 = all;
        s.own0 = own;
    }
    PROCESS_MEMORY_COUNTERS pm{};
    pm.cb = sizeof(pm);
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pm, sizeof(pm))) s.ram_mb = pm.WorkingSetSize >> 20;
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        s.pc_mb = ms.ullTotalPhys >> 20;
        s.pc_used_mb = (ms.ullTotalPhys - ms.ullAvailPhys) >> 20;
    }
}

const Sample& back(const State& s, std::size_t n) { return s.ring[(s.head + kRing - 1 - n) % kRing]; } // 0 = the newest

void sum_up(State& s) {
    s.work.clear();
    double all = 0.0, half = 0.0, cpu = 0.0, gpu = 0.0;
    std::size_t n_half = 0;
    for (std::size_t i = 0; i < s.count; ++i) {
        const Sample& f = back(s, i);
        if (s.now - f.t > kWindowS) break;
        s.work.push_back(f.ms);
        all += f.ms;
        if (s.now - f.t <= 0.5 || n_half == 0) {
            half += f.ms;
            cpu += f.cpu;
            gpu += f.gpu;
            ++n_half;
        }
    }
    if (s.work.empty() || all <= 0.0 || half <= 0.0) return;
    const double nh = static_cast<double>(n_half);
    s.ms = static_cast<float>(half / nh);
    s.fps = 1000.f / s.ms;
    s.cpu_ms = static_cast<float>(cpu / nh);
    s.gpu_ms = static_cast<float>(gpu / nh);
    s.gpu_pct = static_cast<float>(std::clamp(100.0 * gpu / half, 0.0, 100.0));
    s.avg = static_cast<float>(1000.0 * static_cast<double>(s.work.size()) / all);
    // (1 % low: the mean of the slowest hundredth)
    const std::size_t n1 = (std::max)(std::size_t{1}, s.work.size() / 100);
    std::partial_sort(s.work.begin(), s.work.begin() + static_cast<std::ptrdiff_t>(n1), s.work.end(), std::greater<float>());
    double w = 0.0;
    for (std::size_t i = 0; i < n1; ++i) w += s.work[i];
    s.low1 = static_cast<float>(1000.0 * static_cast<double>(n1) / w);
    s.worst = s.work.front();
    s.lo = 1000.f / s.worst;
    s.hi = 1000.f / (std::max)(0.01f, *std::min_element(s.work.begin(), s.work.end()));
}

ImVec4 fps_color(const float fps) { return theme::rgb(fps >= 60.f ? theme::success : fps >= 30.f ? theme::accent : theme::danger); }

void row(const char* name, const ImVec4* c, const char* fmt, ...) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextColored(theme::rgb(theme::muted), "%s", name);
    ImGui::TableNextColumn();
    char b[96];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (std::max)(0.f, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(b).x));
    if (c) ImGui::TextColored(*c, "%s", b);
    else ImGui::TextUnformatted(b);
}

void graph(const State& s, const float w, const float h) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const std::size_t n = (std::min)(kGraph, s.count);
    float top = 33.4f;
    for (std::size_t i = 0; i < n; ++i) top = (std::max)(top, back(s, i).ms);
    top = (std::min)(top, 100.f);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(0, 0, 0, 70), 4.f);
    const float y60 = p.y + h - h * 16.7f / top;
    dl->AddLine(ImVec2(p.x, y60), ImVec2(p.x + w, y60), IM_COL32(255, 255, 255, 45));
    const float step = w / static_cast<float>(kGraph);
    for (std::size_t i = 0; i < n; ++i) {
        const float ms = back(s, i).ms;
        const float x = p.x + w - (static_cast<float>(i) + 1.f) * step;
        const float y = p.y + h - h * (std::min)(1.f, ms / top);
        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + (std::max)(1.f, step), p.y + h), ImGui::GetColorU32(fps_color(1000.f / (std::max)(0.01f, ms))));
    }
    ImGui::Dummy(ImVec2(w, h));
}

} // namespace

bool draw_perf_panel(int& mode, const PerfFrame& f, PerfFacts (*facts)(void*), void* user) {
    static State s;
    const auto t = Clock::now();
    if (mode <= 0) {
        s.last = {};
        s.count = 0;
        s.next_sum = s.next_facts = 0.0;
        return false;
    }
    if (s.last.time_since_epoch().count() != 0) {
        const double ms = std::chrono::duration<double, std::milli>(t - s.last).count();
        s.now += ms * 0.001;
        s.ring[s.head] = {s.now, static_cast<float>(ms), static_cast<float>(f.cpu_ms), static_cast<float>(f.gpu_ms)};
        s.head = (s.head + 1) % kRing;
        s.count = (std::min)(s.count + 1, kRing);
    }
    s.last = t;
    if (s.now >= s.next_sum) {
        s.next_sum = s.now + 0.5;
        sum_up(s);
    }
    if (s.now >= s.next_facts) {
        s.next_facts = s.now + 1.0;
        read_pc(s);
        if (facts) s.facts = facts(user);
    }

    bool changed = false;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + 392.f, vp->WorkPos.y + 56.f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.72f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.f, 9.f));
    if (ImGui::Begin("###feditor_perf", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoScrollbar |
                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav)) {
        // (kept where it can be seen: the window may have been larger the last time)
        const ImVec2 at = ImGui::GetWindowPos(), sz = ImGui::GetWindowSize();
        const ImVec2 in((std::clamp)(at.x, vp->WorkPos.x, (std::max)(vp->WorkPos.x, vp->WorkPos.x + vp->WorkSize.x - sz.x)),
                        (std::clamp)(at.y, vp->WorkPos.y, (std::max)(vp->WorkPos.y, vp->WorkPos.y + vp->WorkSize.y - sz.y)));
        if (in.x != at.x || in.y != at.y) ImGui::SetWindowPos(in);
        const ImVec4 now_c = fps_color(s.fps), low_c = fps_color(s.low1);
        if (mode == 2) {
            ImGui::TextColored(now_c, "%.0f FPS", s.fps);
            ImGui::SameLine();
            ImGui::TextColored(theme::rgb(theme::muted), "1%%  %.0f   CPU %.1f ms   GPU %.1f ms", s.low1, s.cpu_ms, s.gpu_ms);
        } else {
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.7f);
            ImGui::TextColored(now_c, "%.0f FPS", s.fps);
            ImGui::PopFont();
            const float w = 230.f;
            graph(s, w, 42.f);
            if (ImGui::BeginTable("##perf", 2, ImGuiTableFlags_SizingFixedFit, ImVec2(w, 0.f))) {
                ImGui::TableSetupColumn("a", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("b", ImGuiTableColumnFlags_WidthFixed, 120.f);
                row(i18n::tr_lit("Promedio"), nullptr, "%.0f FPS", s.avg);
                row(i18n::tr_lit("Mínimo"), nullptr, "%.0f FPS", s.lo);
                row(i18n::tr_lit("Máximo"), nullptr, "%.0f FPS", s.hi);
                row(i18n::tr_lit("1 % más bajo"), &low_c, "%.0f FPS", s.low1);
                row(i18n::tr_lit("Cuadro más lento"), nullptr, "%.1f ms", s.worst);
                row(i18n::tr_lit("Tiempo por cuadro"), nullptr, "%.1f ms", s.ms);
                row("CPU", nullptr, "%.1f ms", s.cpu_ms);
                row("GPU", nullptr, "%.1f ms", s.gpu_ms);
                row(i18n::tr_lit("Uso de CPU"), nullptr, "%.0f %%  (%.0f %%)", s.cpu_pct, s.own_pct);
                row(i18n::tr_lit("Uso de GPU"), nullptr, "%.0f %%", s.gpu_pct);
                if (s.facts.vram_budget_mb > 0)
                    row(i18n::tr_lit("Memoria de video"), nullptr, "%.1f / %.1f GB", s.facts.vram_used_mb / 1024.0, s.facts.vram_budget_mb / 1024.0);
                row("RAM", nullptr, "%.1f / %.1f GB", s.ram_mb / 1024.0, s.pc_mb / 1024.0);
                ImGui::EndTable();
            }
            if (!s.facts.card.empty()) ImGui::TextColored(theme::rgb(theme::muted), "%s", s.facts.card.c_str());
        }
        if (ImGui::IsWindowHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) ImGui::OpenPopup("##perf_menu");
        if (ImGui::BeginPopup("##perf_menu")) {
            if (ImGui::MenuItem(i18n::tr_lit("Completo"), nullptr, mode == 1)) changed = mode != 1, mode = 1;
            if (ImGui::MenuItem(i18n::tr_lit("Chico"), nullptr, mode == 2)) changed = mode != 2, mode = 2;
            if (ImGui::MenuItem(i18n::tr_lit("Empezar de cero"))) {
                s.count = 0;
                s.next_sum = 0.0;
            }
            ImGui::Separator();
            if (ImGui::MenuItem(i18n::tr_lit("Ocultar"))) changed = true, mode = 0;
            ImGui::EndPopup();
        }
        static float s_over = 0.f;
        s_over = ImGui::IsWindowHovered() ? s_over + ImGui::GetIO().DeltaTime : 0.f;
        if (mode == 1 && s_over > 0.6f)
            ImGui::SetTooltip("%s", i18n::tr_lit("Últimos 30 segundos. Uso de CPU: toda la PC y, entre paréntesis, el editor.\n"
                                                 "Arrastralo para moverlo; clic derecho para achicarlo u ocultarlo."));
    }
    ImGui::End();
    ImGui::PopStyleVar();
    return changed;
}

namespace graphics_card {

Info info() {
    Info out;
    std::wstring want;
    wchar_t env[128]{};
    if (GetEnvironmentVariableW(L"FEDITOR_ADAPTER", env, 128) > 0) want = env;
    for (auto& c : want) c = static_cast<wchar_t>(towlower(c));
    Microsoft::WRL::ComPtr<IDXGIFactory1> f;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(f.GetAddressOf())))) return out;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> a;
    for (UINT i = 0; gfx::fast_adapter(f.Get(), i, a); ++i) {
        DXGI_ADAPTER_DESC1 d{};
        if (FAILED(a->GetDesc1(&d)) || (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
        std::wstring low = d.Description;
        for (auto& c : low) c = static_cast<wchar_t>(towlower(c));
        if (!want.empty() && low.find(want) == std::wstring::npos) continue;
        char utf8[384]{};
        WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, utf8, sizeof(utf8), nullptr, nullptr);
        out.name = utf8;
        out.own_mb = static_cast<std::uint64_t>(d.DedicatedVideoMemory) >> 20;
        break;
    }
    return out;
}

} // namespace graphics_card

} // namespace omsi::ui

#include "gfx/gfx_backend.hpp"
#include "gfx/gpu_choice.hpp"

#include "omsi/editor_version.hpp"
#include "omsi/logger.hpp"

#include <windows.h>
#include <shellapi.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cwctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace omsi::gfx::backend {
namespace {

Kind g_requested = Kind::Auto;
Kind g_active = Kind::D3D12;
std::wstring g_restart_args;

std::filesystem::path exe_dir() {
    wchar_t buf[MAX_PATH * 4]{};
    const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    return std::filesystem::path(std::wstring(buf, n)).parent_path();
}

// The Vulkan DLLs come in several ages, the newest first: each asks more of the driver than the one after it (README.txt
// there). One that does not start is not tried again by this version: <exe>/gfx_vulkan.txt says which one is next.
constexpr const wchar_t* kVulkanSets[] = {L"vkd3d", L"vkd3d\\vulkan13", L"vkd3d\\vulkan11", L"vkd3d\\vulkan11min"};
constexpr int kVulkanSetN = static_cast<int>(std::size(kVulkanSets));
int g_vulkan_set = -1;         // the one this process loaded
bool g_vulkan_stepped = false; // it failed here, and an older one is next
bool vulkan_set_there(int i) {
    std::error_code ec;
    for (const wchar_t* f : {L"dxgi.dll", L"d3d12.dll"})
        if (!std::filesystem::exists(exe_dir() / kVulkanSets[i] / f, ec)) return false;
    return true;
}
int vulkan_set_from(int i) {
    while (i < kVulkanSetN && !vulkan_set_there(i)) ++i;
    return i; // (kVulkanSetN: none)
}
int vulkan_set() {
    std::ifstream f(exe_dir() / L"gfx_vulkan.txt");
    int i = 0;
    std::string version;
    if (!(f >> i >> version) || version != kEditorVersion || i < 0 || i >= kVulkanSetN) i = 0;
    return vulkan_set_from(i);
}

std::wstring lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

bool parse(const std::wstring& raw, Kind& out) {
    std::wstring s = lower(raw);
    while (!s.empty() && std::iswspace(s.back())) s.pop_back();
    while (!s.empty() && std::iswspace(s.front())) s.erase(s.begin());
    if (s == L"auto") out = Kind::Auto;
    else if (s == L"d3d12" || s == L"dx12" || s == L"dx11" || s == L"d3d11") out = Kind::D3D12;
    else if (s == L"vulkan" || s == L"vk" || s == L"vkd3d") out = Kind::Vulkan;
    else if (s == L"warp" || s == L"software" || s == L"cpu") out = Kind::Warp;
    else if (s == L"opengl" || s == L"gl" || s == L"ogl") out = Kind::OpenGL;
    else return false;
    return true;
}

std::string narrow(const std::wstring& w) {
    std::string s;
    for (wchar_t c : w) s.push_back(c < 128 ? static_cast<char>(c) : '?');
    return s;
}

std::string module_path(HMODULE m) {
    wchar_t buf[MAX_PATH * 4]{};
    const DWORD n = m ? GetModuleFileNameW(m, buf, static_cast<DWORD>(std::size(buf))) : 0;
    return narrow(std::wstring(buf, n));
}

// Preload vkd3d-proton + DXVK dxgi by full path. The exe imports d3d12.dll / dxgi.dll with /DELAYLOAD, and
// LoadLibrary("d3d12.dll") returns an already loaded module with that base name, so the renderer binds to
// these instead of the system DLLs.
bool preload_vkd3d() {
    if (GetModuleHandleW(L"d3d12.dll") || GetModuleHandleW(L"dxgi.dll")) {
        omsi::log::warn("GFX_BACKEND vulkan: d3d12/dxgi already loaded (" + module_path(GetModuleHandleW(L"d3d12.dll")) +
                        "), cannot switch");
        return false;
    }
    g_vulkan_set = vulkan_set();
    g_vulkan_stepped = false;
    if (g_vulkan_set >= kVulkanSetN) return false;
    const auto dir = exe_dir() / kVulkanSets[g_vulkan_set];
    for (const wchar_t* f : {L"dxgi.dll", L"d3d12core.dll", L"d3d12.dll"}) {
        const auto p = dir / f;
        std::error_code ec;
        if (std::wstring(f) == L"d3d12core.dll" && !std::filesystem::exists(p, ec)) continue; // (all in d3d12.dll before 2.9)
        if (!LoadLibraryExW(p.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)) {
            omsi::log::warn("GFX_BACKEND vulkan: cannot load " + narrow(p.wstring()) + " err=" +
                            std::to_string(GetLastError()));
            return false;
        }
    }
    omsi::log::info("GFX_BACKEND vulkan: d3d12=" + module_path(GetModuleHandleW(L"d3d12.dll")) +
                    " dxgi=" + module_path(GetModuleHandleW(L"dxgi.dll")));
    return true;
}

// Cheap "would a device be created?" test: D3D12CreateDevice with a null out pointer returns S_FALSE on
// success without creating anything. d3d12.dll missing (Windows 7/8) makes the delay-load throw an SEH
// exception, caught here.
// S_FALSE: yes. E_ABORT: its driver crashed.
HRESULT ask_device(IDXGIAdapter1* adapter) {
    __try {
        return D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return E_ABORT;
    }
}
bool probe_device_impl() {
    using Microsoft::WRL::ComPtr;
    ComPtr<IDXGIFactory4> factory;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(factory.GetAddressOf())))) return false;
    ComPtr<IDXGIAdapter1> adapter;
    if (g_active == Kind::Warp || g_active == Kind::OpenGL) {
        if (FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(adapter.GetAddressOf())))) return false;
        return SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr));
    }
    if (g_active == Kind::D3D12 && !GetModuleHandleW(L"d3d12.dll") && !LoadLibraryW(L"d3d12.dll")) return false; // (Windows 7/8)
    // Every card by itself, in the order the renderer takes them: one whose driver crashes here is not the end of
    // DirectX 12 while the PC has another (a notebook with two). Read first: a mark changes the order.
    std::vector<ComPtr<IDXGIAdapter1>> all;
    for (UINT i = 0; gpu::nth(factory.Get(), i, adapter); ++i) {
        DXGI_ADAPTER_DESC1 desc{};
        adapter->GetDesc1(&desc);
        if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) all.push_back(adapter);
    }
    for (const auto& a : all) {
        gpu::start_begin(a.Get());
        const HRESULT hr = ask_device(a.Get());
        if (SUCCEEDED(hr)) return true;
        gpu::card_refused(a.Get(), hr == E_ABORT);
    }
    return false;
}

bool probe_device() {
    __try {
        return probe_device_impl();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The one after `k`: what this PC has of auto's chain, without those that failed in an earlier start (WARP is last and stays).
Kind next_of(Kind k) {
    do k = k == Kind::D3D12 ? (vulkan_available() ? Kind::Vulkan : Kind::OpenGL) : k == Kind::Vulkan ? Kind::OpenGL : Kind::Warp;
    while (k != Kind::Warp && !gpu::backend_works(name(k)));
    return k;
}

// The new process still counts as automatic: the launcher showed the fallback as if it had been chosen, and saved it.
constexpr const wchar_t* kStillAuto = L"FEDITOR_GFX_AUTO";

// How many times in a row the same backend was started again. (In a folder that cannot be written nothing is remembered
// of the card that failed, and the new process would take it again, for ever.)
constexpr const wchar_t* kAgain = L"FEDITOR_GFX_AGAIN";
int times_again() {
    wchar_t v[8]{};
    return GetEnvironmentVariableW(kAgain, v, 8) > 0 ? _wtoi(v) : 0;
}

bool start_again(const Kind k) {
    wchar_t exe[MAX_PATH * 4]{};
    GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
    std::wstring cmd = GetCommandLineW();
    if (!g_restart_args.empty()) cmd += L" " + g_restart_args;
    cmd += L" --gfx ";
    for (const char* n = name(k); *n; ++n) cmd.push_back(static_cast<wchar_t>(*n));
    SetEnvironmentVariableW(kStillAuto, g_requested == Kind::Auto ? L"1" : nullptr);
    SetEnvironmentVariableW(kAgain, (k == g_active) ? std::to_wstring(times_again() + 1).c_str() : nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        omsi::log::error("GFX_BACKEND: relaunch failed err=" + std::to_string(GetLastError()));
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    omsi::log::warn(std::string("GFX_BACKEND: ") + name(g_active) + " failed, relaunched with " + name(k));
    omsi::log::shutdown();
    return true;
}

} // namespace

const char* name(Kind k) {
    switch (k) {
    case Kind::Auto: return "auto";
    case Kind::D3D12: return "d3d12";
    case Kind::Vulkan: return "vulkan";
    case Kind::Warp: return "warp";
    case Kind::OpenGL: return "opengl";
    }
    return "?";
}

Kind requested() { return g_requested; }
Kind active() { return g_active; }
bool use_warp() { return g_active == Kind::Warp || g_active == Kind::OpenGL; }
bool use_opengl() { return g_active == Kind::OpenGL; }

bool vulkan_available() {
    if (vulkan_set() >= kVulkanSetN) return false;
    // (only looked for, not loaded: the Vulkan loader loads the system dxgi.dll to sort the adapters, and then
    //  vkd3d's dxgi could no longer be preloaded - the Vulkan backend always fell back)
    wchar_t found[MAX_PATH]{};
    return SearchPathW(nullptr, L"vulkan-1.dll", nullptr, MAX_PATH, found, nullptr) > 0;
}

void select_early() {
    Kind k = Kind::Auto;
    const char* source = "default";
    // 1) command line: --gfx <name> (last one wins: a fallback relaunch appends its own)
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        for (int i = 1; i + 1 < argc; ++i)
            if (lower(argv[i]) == L"--gfx" && parse(argv[i + 1], k)) source = "command line";
        LocalFree(argv);
    }
    // 2) environment, 3) <exe>/gfx_backend.txt
    if (std::string(source) == "default") {
        wchar_t env[64]{};
        if (GetEnvironmentVariableW(L"FEDITOR_GFX", env, 64) > 0 && parse(env, k)) source = "FEDITOR_GFX";
    }
    if (std::string(source) == "default") {
        std::wifstream f(exe_dir() / L"gfx_backend.txt");
        std::wstring line;
        if (f && std::getline(f, line) && parse(line, k)) source = "gfx_backend.txt";
    }
    const bool now = std::string(source) == "command line" || std::string(source) == "FEDITOR_GFX"; // asked for this very start
    wchar_t still[4]{};
    const bool still_auto = GetEnvironmentVariableW(kStillAuto, still, 4) > 0;
    SetEnvironmentVariableW(kStillAuto, nullptr);
    g_requested = still_auto ? Kind::Auto : k;
    g_active = (k == Kind::Auto) ? Kind::D3D12 : k;
    // (what failed in an earlier start is not tried at each one - until it is chosen by hand, or a new version)
    if ((k == Kind::Auto || !now) && g_active != Kind::Warp && !gpu::backend_works(name(g_active))) {
        omsi::log::warn(std::string("GFX_BACKEND ") + name(g_active) + " failed in an earlier start: skipped");
        g_active = next_of(g_active);
        if (k != Kind::Auto) g_requested = g_active;
    }

    gpu::start_begin(nullptr);
    if (g_active == Kind::Vulkan && !(vulkan_available() && preload_vkd3d())) {
        omsi::log::warn("GFX_BACKEND vulkan unavailable (vkd3d folder or Vulkan driver missing)");
        gpu::start_end();
        if (relaunch_next()) ExitProcess(0);
    }
    omsi::log::info(std::string("GFX_BACKEND requested=") + name(g_requested) + " (" + source +
                    ") active=" + name(g_active));

    if (!probe_device()) {
        omsi::log::warn(std::string("GFX_BACKEND ") + name(g_active) + ": no D3D12 device can be created");
        gpu::start_end();
        if (relaunch_next()) ExitProcess(0);
    }
    gpu::start_end(); // (the launcher comes now, for as long as it takes; the renderer begins its own)
}

const char* label(Kind k) {
    switch (k) {
    case Kind::Auto: return "Automático";
    case Kind::D3D12: return "DirectX 12";
    case Kind::Vulkan: return "Vulkan";
    case Kind::Warp: return "Software (WARP)";
    case Kind::OpenGL: return "OpenGL";
    }
    return "?";
}

Kind saved() {
    Kind k = Kind::Auto;
    std::wifstream f(exe_dir() / L"gfx_backend.txt");
    std::wstring line;
    if (f && std::getline(f, line)) parse(line, k);
    return k;
}

void save(Kind k) {
    std::ofstream f(exe_dir() / L"gfx_backend.txt", std::ios::trunc);
    if (f) f << name(k) << '\n';
    gpu::backend_chosen(name(k));
    omsi::log::info(std::string("GFX_BACKEND saved choice=") + name(k));
}

// The Vulkan DLLs of this start (or of the one before, which did not come back) failed: true if older ones are next.
bool vulkan_older() {
    if (g_vulkan_stepped) return true;
    const int was = g_vulkan_set >= 0 ? g_vulkan_set : vulkan_set(), next = was < kVulkanSetN ? vulkan_set_from(was + 1) : kVulkanSetN;
    if (next >= kVulkanSetN) return false;
    {
        std::ofstream f(exe_dir() / L"gfx_vulkan.txt", std::ios::trunc);
        if (!(f << next << ' ' << kEditorVersion << '\n')) return false; // (nowhere to remember it: it would go round for ever)
    }
    omsi::log::warn("GFX_BACKEND vulkan: " + narrow(kVulkanSets[was]) + " did not start, next " + narrow(kVulkanSets[next]));
    return g_vulkan_stepped = true;
}
void vulkan_forget() {
    std::error_code ec;
    std::filesystem::remove(exe_dir() / L"gfx_vulkan.txt", ec);
}

bool needs_relaunch(Kind k) {
    if (k == Kind::Auto) return g_requested != Kind::Auto && g_active != Kind::D3D12;
    return k != g_active;
}

bool relaunch_as(Kind k, const std::wstring& extra_args) {
    wchar_t exe[MAX_PATH * 4]{};
    GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
    std::wstring cmd = GetCommandLineW();
    cmd += L" " + extra_args + L" --gfx ";
    const char* n = name(k);
    while (*n) cmd.push_back(static_cast<wchar_t>(*n++));
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        omsi::log::error("GFX_BACKEND: relaunch failed err=" + std::to_string(GetLastError()));
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    omsi::log::info(std::string("GFX_BACKEND: relaunched with ") + name(k) + " (launcher choice)");
    omsi::log::shutdown();
    return true;
}

bool relaunch_next() {
    if (g_active == Kind::Warp) {
        omsi::log::error("GFX_BACKEND: every backend failed (d3d12, vulkan, opengl, warp)");
        MessageBoxW(nullptr,
                    L"No se pudo inicializar ningún backend gráfico (D3D12, Vulkan, OpenGL, WARP).\n"
                    L"Actualizá el driver de la placa de video. Detalles en el log.",
                    L"Feditor", MB_OK | MB_ICONERROR);
        return false;
    }
    if (g_active == Kind::Vulkan && g_vulkan_set >= 0 && vulkan_older()) return start_again(Kind::Vulkan);
    return start_again(next_of(g_active));
}
void set_restart_args(const std::wstring& args) { g_restart_args = args; }
bool relaunch_same() { return times_again() < 3 ? start_again(g_active) : relaunch_next(); }

} // namespace omsi::gfx::backend

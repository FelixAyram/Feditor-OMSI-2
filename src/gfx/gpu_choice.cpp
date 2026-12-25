#include "gfx/gpu_choice.hpp"

#include "gfx/gfx_backend.hpp"
#include "omsi/logger.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace omsi::gfx::gpu {
namespace {

using Microsoft::WRL::ComPtr;

struct Known {
    std::string want, boot, boot_driver;
    int boots = 0; // starts in a row of `boot` that never got to a picture
    bool none = false;
    std::vector<std::pair<std::string, std::string>> bad; // driver, name
};
Known g_known;
bool g_read = false;
std::mutex g_mu;
std::atomic<bool> g_starting{false};
std::string g_card, g_driver;
int g_others = 0; // cards of this PC that have not failed, besides this one

std::filesystem::path file() {
    wchar_t buf[MAX_PATH * 4]{};
    const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    return std::filesystem::path(std::wstring(buf, n)).parent_path() / L"gfx_gpu.txt";
}
Known& known() {
    if (g_read) return g_known;
    g_read = true;
    std::ifstream f(file());
    for (std::string l; std::getline(f, l);) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        const auto s = l.find(' ');
        const std::string k = l.substr(0, s), v = s == std::string::npos ? std::string() : l.substr(s + 1);
        if (k == "want") g_known.want = v;
        else if (k == "none") g_known.none = true;
        else if (k == "boot" || k == "bad") {
            const auto t = v.find(' ');
            if (t == std::string::npos) continue;
            if (k == "bad") g_known.bad.push_back({v.substr(0, t), v.substr(t + 1)});
            else if (const auto u = v.find(' ', t + 1); u != std::string::npos)
                g_known.boots = std::atoi(v.c_str()), g_known.boot_driver = v.substr(t + 1, u - t - 1), g_known.boot = v.substr(u + 1);
        }
    }
    if (g_known.boots >= 3) { // three starts in a row that ended before the first picture (killed, frozen)
        g_known.bad.push_back({g_known.boot_driver, g_known.boot});
        g_known.boots = 0, g_known.boot.clear();
    }
    return g_known;
}
void write() {
    const auto& k = g_known;
    std::ofstream f(file(), std::ios::trunc);
    if (!k.want.empty()) f << "want " << k.want << '\n';
    if (k.none) f << "none 1\n";
    if (!k.boot.empty()) f << "boot " << k.boots << ' ' << k.boot_driver << ' ' << k.boot << '\n';
    for (const auto& [d, n] : k.bad) f << "bad " << d << ' ' << n << '\n';
}
std::string name_of(const DXGI_ADAPTER_DESC1& d) {
    char u[384]{};
    WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, u, sizeof(u), nullptr, nullptr);
    return u;
}
std::string driver_of(IDXGIAdapter1* a) {
    LARGE_INTEGER v{};
    if (!a || FAILED(a->CheckInterfaceSupport(__uuidof(IDXGIDevice), &v))) return "0";
    return std::to_string(HIWORD(v.HighPart)) + "." + std::to_string(LOWORD(v.HighPart)) + "." + std::to_string(HIWORD(v.LowPart)) + "." + std::to_string(LOWORD(v.LowPart));
}
bool is_bad(const std::string& name, const std::string& driver) {
    const auto& b = known().bad;
    return std::find(b.begin(), b.end(), std::pair{driver, name}) != b.end();
}
struct Found {
    ComPtr<IDXGIAdapter1> a;
    DXGI_ADAPTER_DESC1 d{};
    std::string name;
    bool bad = false;
};
std::vector<Found> found(IDXGIFactory1* factory) {
    std::vector<Found> v;
    ComPtr<IDXGIFactory6> f6;
    // (Windows before 10 1803 cannot say which is the fast one: its own order)
    factory->QueryInterface(IID_PPV_ARGS(f6.GetAddressOf()));
    for (UINT i = 0; i < 16; ++i) {
        Found c;
        if (FAILED(f6 ? f6->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(c.a.GetAddressOf())) : factory->EnumAdapters1(i, c.a.GetAddressOf()))) break;
        c.a->GetDesc1(&c.d);
        c.name = name_of(c.d);
        c.bad = is_bad(c.name, driver_of(c.a.Get()));
        v.push_back(std::move(c));
    }
    const std::string want = known().want;
    std::stable_sort(v.begin(), v.end(), [&](const Found& a, const Found& b) {
        const auto rank = [&](const Found& c) { return c.bad ? 2 : !want.empty() && c.name == want ? 0 : 1; };
        return rank(a) < rank(b);
    });
    return v;
}

} // namespace

bool nth(IDXGIFactory1* factory, const UINT i, ComPtr<IDXGIAdapter1>& out) {
    std::scoped_lock l(g_mu);
    out.Reset();
    auto v = found(factory);
    if (i >= v.size()) return false;
    out = v[i].a;
    return true;
}

std::vector<Card> cards() {
    std::scoped_lock l(g_mu);
    std::vector<Card> out;
    ComPtr<IDXGIFactory1> f;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(f.GetAddressOf())))) return out;
    for (const auto& c : found(f.Get()))
        if (!(c.d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) out.push_back({c.name, static_cast<unsigned long long>(c.d.DedicatedVideoMemory) >> 20, c.bad});
    return out;
}

std::string chosen() {
    std::scoped_lock l(g_mu);
    return known().want;
}
void choose(const std::string& name) {
    std::scoped_lock l(g_mu);
    auto& k = known();
    k.want = name;
    k.none = false;
    k.boots = 0;
    if (name.empty()) k.bad.clear();
    else std::erase_if(k.bad, [&](const auto& b) { return b.second == name; });
    write();
}
bool none_works() {
    std::scoped_lock l(g_mu);
    return known().none;
}

void start_begin(IDXGIAdapter1* card) {
    DXGI_ADAPTER_DESC1 d{};
    if (!card || FAILED(card->GetDesc1(&d))) return;
    g_card = name_of(d), g_driver = driver_of(card);
    if (backend::active() == backend::Kind::D3D12) {
        int others = 0;
        for (const auto& c : cards()) others += !c.failed && c.name != g_card;
        std::scoped_lock l(g_mu);
        g_others = others;
        auto& k = known();
        k.boots = k.boot == g_card ? k.boots + 1 : 1;
        k.boot = g_card, k.boot_driver = g_driver;
        write();
    }
    g_starting = true;
}
void start_ready() {
    if (!g_starting.exchange(false) || backend::active() != backend::Kind::D3D12) return;
    std::scoped_lock l(g_mu);
    g_known.boot.clear(), g_known.boots = 0;
    write();
}
bool starting() { return g_starting; }

bool start_failed(const char* why) {
    if (!g_starting.exchange(false)) return false;
    const bool other = g_others > 0;
    log::error("GFX_GPU: \"" + g_card + "\" driver " + g_driver + " failed while starting: " + why);
    if (backend::active() == backend::Kind::D3D12) {
        std::unique_lock l(g_mu, std::try_to_lock); // (it may be a crash with the lock held)
        auto& k = g_known;
        if (!is_bad(g_card, g_driver)) k.bad.push_back({g_driver, g_card});
        k.boot.clear(), k.boots = 0;
        if (!other) k.none = true;
        write();
    }
    if (other && backend::active() == backend::Kind::D3D12) return backend::relaunch_as(backend::Kind::D3D12, L"");
    return backend::relaunch_next();
}

bool driver_module(const void* address) {
    HMODULE m = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(address), &m) || !m) return false;
    wchar_t p[MAX_PATH]{};
    GetModuleFileNameW(m, p, MAX_PATH);
    std::wstring s = p;
    if (const auto at = s.find_last_of(L"\\/"); at != std::wstring::npos) s.erase(0, at + 1);
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    for (const wchar_t* b : {L"nv", L"ati", L"amd", L"igd", L"igc", L"ig1", L"ig9", L"ig7", L"ig8", L"d3d12", L"dxgi", L"dxcore", L"qcdx"})
        if (s.rfind(b, 0) == 0) return true;
    return false;
}

} // namespace omsi::gfx::gpu

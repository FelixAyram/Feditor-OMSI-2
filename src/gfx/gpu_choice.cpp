#include "gfx/gpu_choice.hpp"

#include "gfx/gfx_backend.hpp"
#include "omsi/editor_version.hpp"
#include "omsi/logger.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <utility>

namespace omsi::gfx::gpu {
namespace {

using Microsoft::WRL::ComPtr;

// A start (or a first try of FSR) being watched: whose it is, to tell one that died from one still going in another window.
struct Mark {
    DWORD pid = 0;
    unsigned long long born = 0;
};
struct Known {
    std::string want;
    std::vector<std::pair<std::string, std::string>> bad; // driver, name
    bool none = false;               // every card failed under DirectX 12 (with this version of the editor)
    std::vector<std::string> failed; // the other backends that did (same)
    // the start being watched
    Mark run;
    bool made = false; // the renderer is up: what is missing is the map and its first pictures
    int others = 0;    // cards that had not failed, besides this one
    std::string backend, driver, card;
    // starts in a row that ended with the renderer up and no pictures yet
    int died = 0;
    std::string died_of;
    Mark fsr; // FSR 3.1's first pictures
    bool fsr_off = false;
    std::vector<std::string> say; // what failed and has not been told yet
};
Known g_known;
bool g_read = false;
std::mutex g_mu;
std::atomic<bool> g_starting{false};
bool g_watched = false; // the editor's own start is over or past making the renderer: other renderers are not a start
std::string g_card, g_driver;
int g_others = 0; // cards of this PC that have not failed, besides this one

std::filesystem::path file() {
    wchar_t buf[MAX_PATH * 4]{};
    const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    return std::filesystem::path(std::wstring(buf, n)).parent_path() / L"gfx_gpu.txt";
}
unsigned long long born_at(HANDLE p) {
    FILETIME c{}, e{}, k{}, u{};
    return GetProcessTimes(p, &c, &e, &k, &u) ? (static_cast<unsigned long long>(c.dwHighDateTime) << 32) | c.dwLowDateTime : 0;
}
Mark self() { return {GetCurrentProcessId(), born_at(GetCurrentProcess())}; }
bool is_self(const Mark& m) { return m.pid == GetCurrentProcessId() && m.born == born_at(GetCurrentProcess()); }
bool alive(const Mark& m) {
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, m.pid);
    if (!p) return false;
    DWORD code = 0;
    const bool yes = born_at(p) == m.born && GetExitCodeProcess(p, &code) && code == STILL_ACTIVE;
    CloseHandle(p);
    return yes;
}

Known load() {
    Known k;
    std::ifstream f(file());
    for (std::string l; std::getline(f, l);) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        const auto s = l.find(' ');
        const std::string key = l.substr(0, s), v = s == std::string::npos ? std::string() : l.substr(s + 1);
        std::istringstream in(v);
        const auto rest = [&] {
            std::string r;
            std::getline(in >> std::ws, r);
            return r;
        };
        if (key == "want") k.want = v;
        else if (key == "none") k.none = v == kEditorVersion; // (another version tries again)
        else if (key == "fsr_off") k.fsr_off = v == kEditorVersion;
        else if (key == "failed") {
            std::string b, ver;
            if (in >> b >> ver && ver == kEditorVersion) k.failed.push_back(b);
        } else if (key == "bad") {
            std::string d;
            if (in >> d) k.bad.push_back({d, rest()});
        } else if (key == "start") {
            in >> k.run.pid >> k.run.born >> k.made >> k.others >> k.backend >> k.driver;
            k.card = rest();
        } else if (key == "died") {
            in >> k.died;
            k.died_of = rest();
        } else if (key == "fsr") in >> k.fsr.pid >> k.fsr.born;
        else if (key == "say") k.say.push_back(v);
    }
    return k;
}
void write() {
    const auto& k = g_known;
    std::ofstream f(file(), std::ios::trunc);
    if (!k.want.empty()) f << "want " << k.want << '\n';
    for (const auto& [d, n] : k.bad) f << "bad " << d << ' ' << n << '\n';
    if (k.none) f << "none " << kEditorVersion << '\n';
    for (const auto& b : k.failed) f << "failed " << b << ' ' << kEditorVersion << '\n';
    if (k.run.pid) f << "start " << k.run.pid << ' ' << k.run.born << ' ' << k.made << ' ' << k.others << ' ' << k.backend << ' ' << k.driver << ' ' << k.card << '\n';
    if (k.died) f << "died " << k.died << ' ' << k.died_of << '\n';
    if (k.fsr.pid) f << "fsr " << k.fsr.pid << ' ' << k.fsr.born << '\n';
    if (k.fsr_off) f << "fsr_off " << kEditorVersion << '\n';
    for (const auto& s : k.say) f << "say " << s << '\n';
}

void tell(Known& k, const std::string& what) {
    if (std::find(k.say.begin(), k.say.end(), what) == k.say.end()) k.say.push_back(what);
}
void card_failed(Known& k, const std::string& driver, const std::string& card) {
    if (const std::pair b{driver, card}; std::find(k.bad.begin(), k.bad.end(), b) == k.bad.end()) k.bad.push_back(b);
    tell(k, "DirectX 12 (" + card + ")");
}
void backend_failed(Known& k, const std::string& name) {
    if (name == "vulkan" && backend::vulkan_older()) return; // (not Vulkan itself yet)
    if (std::find(k.failed.begin(), k.failed.end(), name) == k.failed.end()) k.failed.push_back(name);
    tell(k, name == "vulkan" ? "Vulkan" : name == "opengl" ? "OpenGL" : name);
}
void fsr_failed(Known& k) {
    k.fsr = {};
    k.fsr_off = true;
    tell(k, "FSR 3.1");
}
// The start noted in `k` is known to have failed.
void start_lost(Known& k) {
    if (is_self(k.fsr)) fsr_failed(k); // (it was being tried just then: neither the card's fault nor the backend's)
    else if (k.backend != "d3d12") backend_failed(k, k.backend);
    else {
        if (k.card.empty()) tell(k, "DirectX 12");
        else card_failed(k, k.driver, k.card);
        if (k.card.empty() || k.others <= 0) k.none = true;
    }
    k.run = {};
    k.died = 0;
}
// What the starts before this one left behind: one that just vanished (the driver ends the process, a frozen screen)
// ran nothing of ours on its way out, only its mark is still there.
Known& known() {
    if (g_read) return g_known;
    g_read = true;
    auto& k = g_known = load();
    bool news = false;
    if (k.fsr.pid && !alive(k.fsr)) {
        news = true;
        log::warn("GFX_GPU: the editor ended while FSR 3.1 drew its first pictures: not used");
        if (k.fsr.pid == k.run.pid) k.run = {}; // (neither the card's fault nor the backend's)
        fsr_failed(k);
    }
    if (k.run.pid && !alive(k.run)) {
        news = true;
        const std::string who = k.backend + ' ' + k.driver + ' ' + k.card;
        k.died = k.made ? (k.died_of == who ? k.died + 1 : 1) : 0;
        k.died_of = who;
        log::warn("GFX_GPU: the start before (" + who + ") ended " + (k.made ? "before its first pictures, " + std::to_string(k.died) + " in a row" : "while making the renderer"));
        // (once is enough while the renderer is made, a second or two; the map takes longer, and somebody may have closed it)
        if (!k.made || k.died >= 2) start_lost(k);
        k.run = {};
    }
    if (news) write();
    return k;
}
// The file as it is now (another window may have written), changed and written.
template <class F> void change(F&& f) {
    (void)known();
    g_known = load();
    f(g_known);
    write();
}
std::string name_of(const DXGI_ADAPTER_DESC1& d) {
    char u[384]{};
    WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, u, sizeof(u), nullptr, nullptr);
    return u;
}
// (this loads the driver: one that falls right there must not take the editor along, nor leave g_mu held)
HRESULT ask_driver(IDXGIAdapter1* a, LARGE_INTEGER* v) {
    __try {
        return a->CheckInterfaceSupport(__uuidof(IDXGIDevice), v);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return E_FAIL;
    }
}
std::string driver_of(IDXGIAdapter1* a) {
    LARGE_INTEGER v{};
    if (!a || FAILED(ask_driver(a, &v))) return "0";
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
    change([&](Known& k) {
        k.want = name;
        k.none = k.fsr_off = false;
        k.died = 0;
        k.failed.clear();
        if (name.empty()) k.bad.clear();
        else std::erase_if(k.bad, [&](const auto& b) { return b.second == name; });
    });
}
bool backend_works(const std::string& name) {
    std::scoped_lock l(g_mu);
    const auto& k = known();
    return name == "d3d12" ? !k.none : std::find(k.failed.begin(), k.failed.end(), name) == k.failed.end();
}
void backend_chosen(const std::string& name) {
    std::scoped_lock l(g_mu);
    change([&](Known& k) {
        k.died = 0;
        if (name == "d3d12" || name == "auto") k.none = false, k.bad.clear();
        if ((name == "auto" || name == "vulkan") && std::erase(k.failed, "vulkan")) backend::vulkan_forget();
        if (name == "auto") k.failed.clear();
        else std::erase(k.failed, name);
    });
}

void start_begin(IDXGIAdapter1* card) {
    if (g_watched || backend::active() == backend::Kind::Warp) return;
    DXGI_ADAPTER_DESC1 d{};
    const bool have = card && SUCCEEDED(card->GetDesc1(&d));
    g_card = have ? name_of(d) : std::string();
    g_driver = have ? driver_of(card) : "0";
    int others = 0;
    if (have && backend::active() == backend::Kind::D3D12)
        for (const auto& c : cards()) others += !c.failed && c.name != g_card;
    std::scoped_lock l(g_mu);
    g_others = others;
    change([&](Known& k) {
        k.run = self();
        k.made = false;
        k.others = others;
        k.backend = backend::name(backend::active()), k.driver = g_driver, k.card = g_card;
    });
    if (static bool s_once = false; !std::exchange(s_once, true)) std::atexit(start_end); // (closed by hand while it loads)
    g_starting = true;
}
void start_made() {
    if (!g_starting || g_watched) return;
    g_watched = true;
    std::scoped_lock l(g_mu);
    change([](Known& k) { k.made = k.made || is_self(k.run); });
}
void start_ready() {
    g_watched = true;
    if (!g_starting) return;
    start_end();
    std::scoped_lock l(g_mu);
    if (known().died) change([](Known& k) { k.died = 0; });
}
void start_end() {
    g_starting = false;
    std::unique_lock l(g_mu, std::try_to_lock);
    if (!l) return;
    if (is_self(known().run) || is_self(known().fsr))
        change([](Known& k) {
            if (is_self(k.run)) k.run = {};
            if (is_self(k.fsr)) k.fsr = {};
        });
}
void start_own_crash() {
    if (g_watched) start_end();
}
bool starting() { return g_starting; }

void card_refused(IDXGIAdapter1* card, const bool fell) {
    DXGI_ADAPTER_DESC1 d{};
    if (backend::active() != backend::Kind::D3D12 || !card || FAILED(card->GetDesc1(&d))) return;
    const std::string name = name_of(d), driver = driver_of(card);
    log::warn("GFX_GPU: \"" + name + "\" driver " + driver + (fell ? " crashed" : " refused") + " when asked for a DirectX 12 device");
    std::scoped_lock l(g_mu);
    change([&](Known& k) {
        if (fell) card_failed(k, driver, name);
        else if (const std::pair b{driver, name}; std::find(k.bad.begin(), k.bad.end(), b) == k.bad.end()) k.bad.push_back(b);
    });
}

bool start_failed(const char* why) {
    if (!g_starting.exchange(false)) return false;
    log::error(std::string("GFX_GPU: ") + backend::name(backend::active()) + " \"" + g_card + "\" driver " + g_driver + " failed while starting: " + why);
    bool again = false; // the same backend: with another card, or without FSR
    {
        std::unique_lock l(g_mu, std::try_to_lock); // (it may be a crash with the lock held)
        auto& k = g_known;
        again = is_self(k.fsr) || (g_others > 0 && backend::active() == backend::Kind::D3D12);
        k.backend = backend::name(backend::active()), k.driver = g_driver, k.card = g_card, k.others = g_others;
        start_lost(k);
        write();
    }
    return again ? backend::relaunch_same() : backend::relaunch_next();
}

std::vector<std::string> take_news() {
    std::scoped_lock l(g_mu);
    auto v = known().say;
    if (!v.empty()) change([](Known& k) { k.say.clear(); });
    return v;
}
std::string card_in_use() { return g_card; }

bool upscaler_off() {
    std::scoped_lock l(g_mu);
    return known().fsr_off;
}
void upscaler_try() {
    std::scoped_lock l(g_mu);
    change([](Known& k) { k.fsr = self(); });
}
void upscaler_fine() {
    std::scoped_lock l(g_mu);
    if (is_self(known().fsr)) change([](Known& k) { k.fsr = {}; });
}
void upscaler_failed() {
    std::scoped_lock l(g_mu);
    change([](Known& k) { fsr_failed(k); });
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

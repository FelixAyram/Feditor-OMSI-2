#include "gfx/streamline.hpp"

#include "omsi/logger.hpp"
#include "omsi/options.hpp"

#include <windows.h>

#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <type_traits>

#pragma comment(lib, "wintrust.lib")
#pragma comment(lib, "crypt32.lib")

namespace omsi::gfx::streamline {
namespace {

using namespace DirectX;
using Microsoft::WRL::ComPtr;

// ---- What this file needs of Streamline 2.14's binary interface, declared here (its layout is public, MIT) ----
constexpr std::uint64_t kVersion = (2ull << 48) | (14ull << 32) | (16ull << 16) | 0xfedcull;
constexpr std::uint32_t kDlss = 0; // the feature
constexpr float kUnset = 3.40282346638528859811704183484516925440e38f;

struct Head { // every structure starts with it
    void* next = nullptr;
    GUID type{};
    std::size_t version = 1;
};
struct Preferences {
    Head head{nullptr, {0x1ca10965, 0xbf8e, 0x432b, {0x8d, 0xa1, 0x67, 0x16, 0xd8, 0x79, 0xfb, 0x14}}, 1};
    bool console = false;
    std::uint32_t log_level = 1;
    const wchar_t** plugin_paths = nullptr;
    std::uint32_t plugin_path_count = 0;
    const wchar_t* log_path = nullptr; // (none: no file)
    void* allocate = nullptr;
    void* release = nullptr;
    void (*log)(std::uint32_t kind, const char* text) = nullptr;
    std::uint64_t flags = 0;
    const std::uint32_t* features = nullptr;
    std::uint32_t feature_count = 0;
    std::uint32_t app_id = 0;
    std::uint32_t engine = 0; // its own
    const char* engine_version = nullptr;
    const char* project_id = nullptr;
    std::uint32_t api = 1; // Direct3D 12
};
static_assert(offsetof(Preferences, api) == 136);
// the command list is left to its owner to set up again; no proxies but the ones asked for; inputs are given per frame.
// (Without the two that let it download newer versions of itself: this program downloads nothing.)
constexpr std::uint64_t kFlags = (1ull << 0) | (1ull << 2) | (1ull << 7);

struct Adapter {
    Head head{nullptr, {0x0677315f, 0xa746, 0x4492, {0x9f, 0x42, 0xcb, 0x61, 0x42, 0xc9, 0xc3, 0xd4}}, 1};
    std::uint8_t* luid = nullptr;
    std::uint32_t luid_size = 0;
    void* vulkan = nullptr;
};
struct Viewport {
    Head head{nullptr, {0x171b6435, 0x9b3c, 0x4fc8, {0x99, 0x94, 0xfb, 0xe5, 0x25, 0x69, 0xaa, 0xa4}}, 1};
    std::uint32_t id = 0;
};
struct Texture {
    Head head{nullptr, {0x3a9d70cf, 0x2418, 0x4b72, {0x83, 0x91, 0x13, 0xf8, 0x72, 0x1c, 0x72, 0x61}}, 1};
    char kind = 0; // 2D
    void* native = nullptr;
    void* memory = nullptr;
    void* view = nullptr;
    std::uint32_t state = 0;
    std::uint32_t w = 0, h = 0, format = 0, mips = 0, layers = 0;
    std::uint64_t address = 0;
    std::uint32_t flags = 0, usage = 0;
    std::uint16_t inner = 0, reserved = 0;
};
static_assert(offsetof(Texture, state) == 64 && offsetof(Texture, address) == 88 && sizeof(Texture) == 112);
struct Tag {
    Head head{nullptr, {0x4c6a5aad, 0xb445, 0x496c, {0x87, 0xff, 0x1a, 0xf3, 0x84, 0x5b, 0xe6, 0x53}}, 1};
    Texture* texture = nullptr;
    std::uint32_t what = 0;
    std::int32_t life = 2; // unchanged until it has been evaluated
    std::uint32_t top = 0, left = 0, w = 0, h = 0;
};
static_assert(offsetof(Tag, top) == 48 && sizeof(Tag) == 64);
constexpr std::uint32_t kDepth = 0, kMotion = 1, kColorIn = 3, kColorOut = 4, kBiasCurrent = 29;

struct Constants {
    Head head{nullptr, {0xdcd35ad7, 0x4e4a, 0x4bad, {0xa9, 0x0c, 0xe0, 0xc4, 0x9e, 0xb2, 0x3a, 0xfe}}, 2};
    XMFLOAT4X4 view_to_clip{}, clip_to_view{}, clip_to_lens{}, clip_to_prev{}, prev_to_clip{};
    XMFLOAT2 jitter{}, motion_scale{1.f, 1.f}, pinhole{};
    XMFLOAT3 eye{}, up{}, right{}, forward{};
    float near_m = 0.f, far_m = 0.f, fov = 0.f, aspect = 1.f, motion_invalid = kUnset;
    char depth_inverted = 1, camera_motion = 1, motion_3d = 0, reset = 0, ortho = 0, dilated = 0, jittered = 0;
    float min_separation = 40.f;
};
static_assert(offsetof(Constants, jitter) == 352 && offsetof(Constants, near_m) == 424 && offsetof(Constants, min_separation) == 452);

enum Mode : std::uint32_t { kOff = 0, kPerformance = 1, kBalanced = 2, kQuality = 3, kUltraPerformance = 4, kDlaa = 6 };
struct Options {
    Head head{nullptr, {0x6ac826e4, 0x4c61, 0x4101, {0xa9, 0x2d, 0x63, 0x8d, 0x42, 0x10, 0x57, 0xb8}}, 3};
    std::uint32_t mode = kOff, out_w = 0, out_h = 0;
    float sharpness = 0.f, pre_exposure = 1.f, exposure_scale = 1.f;
    char hdr = 0, invert_x = 0, invert_y = 0;
    std::uint32_t presets[6]{}; // NVIDIA's own choice
    char auto_exposure = 0, alpha = 0;
};
static_assert(offsetof(Options, presets) == 60 && offsetof(Options, auto_exposure) == 84);
struct Sizes {
    Head head{nullptr, {0xef1d0957, 0xfd58, 0x4df7, {0xb5, 0x04, 0x8b, 0x69, 0xd8, 0xaa, 0x6b, 0x76}}, 1};
    std::uint32_t w = 0, h = 0;
    float sharpness = 0.f;
    std::uint32_t min_w = 0, min_h = 0, max_w = 0, max_h = 0;
};

struct Token; // a frame's, its own
enum : int { kOk = 0, kOldDriver = 2, kOldWindows = 3, kNoCard = 6, kCardUnsupported = 7, kFell = -1 };

struct Api {
    int (*init)(const Preferences&, std::uint64_t);
    int (*shutdown)();
    int (*supported)(std::uint32_t, const Adapter&);
    int (*set_device)(void*);
    int (*upgrade)(void**);
    int (*function)(std::uint32_t, const char*, void*&);
    int (*token)(Token*&, const std::uint32_t*);
    int (*constants)(const Constants&, const Token&, const Viewport&);
    int (*tags)(const Token&, const Viewport&, const Tag*, std::uint32_t, void*);
    int (*evaluate)(std::uint32_t, const Token&, const Head* const*, std::uint32_t, void*);
    int (*free)(std::uint32_t, const Viewport&);
    // sl.dlss.dll's
    int (*sizes)(const Options&, Sizes&);
    int (*options)(const Viewport&, const Options&);
};

// ---- This side ----
struct State {
    Api api{};
    HMODULE module = nullptr; // (kept until the program ends)
    bool running = false, ended = false;
    ID3D12Device* device = nullptr; // whose it is while it runs
    ComPtr<IDXGISwapChain3> native; // under the wrapped one
    unsigned vendor = 0;
    bool native_d3d = true, card_known = false;
    int drawn = 0;
};
State& g() {
    static State s;
    return s;
}

// It is somebody else's library: a crash in it is a no, never the end of the editor.
template <class F> int guarded(F&& f) {
    __try {
        return f();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return kFell;
    }
}

const std::filesystem::path& folder() {
    static const std::filesystem::path p = [] {
        wchar_t buf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        return std::filesystem::path(buf).parent_path();
    }();
    return p;
}
const wchar_t* const kFiles[] = {L"sl.interposer.dll", L"sl.common.dll", L"sl.dlss.dll", L"nvngx_dlss.dll"};

// There while it is being tried: what it finds at the next start is a try that ended the editor
std::filesystem::path trying() { return options::editor_ui_prefs_path().parent_path() / "feditor_dlss.txt"; }
void tried() {
    std::error_code ec;
    std::filesystem::remove(trying(), ec);
}

// Signed, whole, and by NVIDIA: what their guide asks before loading it (it does the same with the files it loads itself)
bool signed_by_nvidia(const std::wstring& path) {
    WINTRUST_FILE_INFO file{};
    file.cbStruct = sizeof file;
    file.pcwszFilePath = path.c_str();
    WINTRUST_DATA d{};
    d.cbStruct = sizeof d;
    d.dwUIChoice = WTD_UI_NONE;
    d.fdwRevocationChecks = WTD_REVOKE_NONE;
    d.dwUnionChoice = WTD_CHOICE_FILE;
    d.pFile = &file;
    d.dwStateAction = WTD_STATEACTION_VERIFY;
    d.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL; // (nothing asked of the network)
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const HWND none = static_cast<HWND>(INVALID_HANDLE_VALUE);
    bool ok = WinVerifyTrust(none, &action, &d) == ERROR_SUCCESS;
    if (ok) {
        ok = false;
        CRYPT_PROVIDER_DATA* const prov = WTHelperProvDataFromStateData(d.hWVTStateData);
        CRYPT_PROVIDER_SGNR* const signer = prov ? WTHelperGetProvSignerFromChain(prov, 0, FALSE, 0) : nullptr;
        CRYPT_PROVIDER_CERT* const cert = signer ? WTHelperGetProvCertFromChain(signer, 0) : nullptr;
        wchar_t name[128]{};
        if (cert && cert->pCert && CertGetNameStringW(cert->pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, name, 128) > 1)
            ok = _wcsicmp(name, L"NVIDIA Corporation") == 0;
    }
    d.dwStateAction = WTD_STATEACTION_CLOSE;
    (void)WinVerifyTrust(none, &action, &d);
    return ok;
}

void on_log(const std::uint32_t kind, const char* text) {
    if (!text || kind == 0) return; // (what it says of itself all the time)
    static int s_said = 0;
    if (++s_said > 60) return;
    std::string s = text;
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    log::warn("DLSS (Streamline): " + s);
}

const char* load() {
    State& s = g();
    if (s.module) return "";
    const std::wstring path = (folder() / kFiles[0]).wstring();
    if (!signed_by_nvidia(path)) return "sl.interposer.dll no tiene la firma de NVIDIA: volvé a bajarlo de su página oficial.";
    HMODULE m = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) return "No se pudo cargar sl.interposer.dll.";
    bool whole = true;
    const auto get = [&](auto& f, const char* name) {
        f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(GetProcAddress(m, name));
        whole = whole && f;
    };
    get(s.api.init, "slInit");
    get(s.api.shutdown, "slShutdown");
    get(s.api.supported, "slIsFeatureSupported");
    get(s.api.set_device, "slSetD3DDevice");
    get(s.api.upgrade, "slUpgradeInterface");
    get(s.api.function, "slGetFeatureFunction");
    get(s.api.token, "slGetNewFrameToken");
    get(s.api.constants, "slSetConstants");
    get(s.api.tags, "slSetTagForFrame");
    get(s.api.evaluate, "slEvaluateFeature");
    get(s.api.free, "slFreeResources");
    if (!whole) {
        FreeLibrary(m);
        return "La versión de Streamline es demasiado vieja: hace falta la 2.14 o una posterior.";
    }
    s.module = m;
    return "";
}

const char* why_not(const int rc) {
    switch (rc) {
    case kOldDriver: return "DLSS necesita un controlador de NVIDIA más nuevo.";
    case kOldWindows: return "DLSS necesita una versión de Windows más nueva.";
    case kNoCard:
    case kCardUnsupported: return "Esta placa no admite DLSS: hace falta una NVIDIA RTX.";
    default: return "DLSS no pudo arrancar en esta PC. El registro dice por qué.";
    }
}

class Dlss final : public upscale::Upscaler {
public:
    ~Dlss() override {
        if (g().running) (void)guarded([&] { return g().api.free(kDlss, view_); });
    }
    bool init(const UINT scene_w, const UINT scene_h, const UINT window_w, const UINT window_h) {
        // how much smaller each mode may draw (they overlap: the scale may change from frame to frame)
        const std::uint32_t modes[] = {kDlaa, kQuality, kBalanced, kPerformance, kUltraPerformance};
        for (int i = 0; i < 5; ++i) {
            Options o{};
            o.mode = modes[i];
            o.out_w = window_w;
            o.out_h = window_h;
            range_[i].mode = modes[i];
            if (guarded([&] { return g().api.sizes(o, range_[i].size); }) != kOk) range_[i].mode = kOff;
        }
        const float k = static_cast<float>(scene_w) / static_cast<float>((std::max)(1u, window_w));
        // the mode meant for this scale (1, 1/1.5, 1/1.72, 1/2, 1/3), then whichever takes it
        first_ = k > 0.99f ? 0 : k > 0.62f ? 1 : k > 0.54f ? 2 : k > 0.40f ? 3 : 4;
        return pick(scene_w, scene_h) != kOff;
    }
    bool record(const upscale::Frame& f) override {
        if (!f.cmd || !f.color || !f.depth || !f.motion || !f.output) return false;
        const Api& api = g().api;
        Options o{};
        o.mode = pick(f.drawn_w, f.drawn_h);
        o.out_w = f.window_w;
        o.out_h = f.window_h;
        if (o.mode == kOff) {
            log::warn("DLSS: no mode for " + std::to_string(f.drawn_w) + "x" + std::to_string(f.drawn_h));
            return false;
        }
        Constants c = constants(f);
        constexpr std::uint32_t kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        Texture tex[5];
        Tag tag[5];
        std::uint32_t n = 0;
        const auto add = [&](const std::uint32_t what, ID3D12Resource* r, const std::uint32_t state, const UINT w, const UINT h) {
            tex[n].native = r;
            tex[n].state = state;
            tag[n].texture = &tex[n];
            tag[n].what = what;
            tag[n].w = w;
            tag[n].h = h;
            ++n;
        };
        add(kColorIn, f.color, kRead, f.drawn_w, f.drawn_h);
        add(kColorOut, f.output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, f.window_w, f.window_h);
        add(kDepth, f.depth, kRead | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, f.drawn_w, f.drawn_h);
        add(kMotion, f.motion, kRead, f.drawn_w, f.drawn_h);
        if (f.reactive) add(kBiasCurrent, f.reactive, kRead, f.drawn_w, f.drawn_h);
        const char* step = "";
        const int rc = guarded([&] {
            Token* token = nullptr;
            const Head* const in[] = {&view_.head};
            step = "frame token";
            if (const int r = api.token(token, nullptr); r != kOk || !token) return r != kOk ? r : -2;
            step = "options";
            if (const int r = api.options(view_, o); r != kOk) return r;
            step = "constants";
            if (const int r = api.constants(c, *token, view_); r != kOk) return r;
            step = "tags";
            if (const int r = api.tags(*token, view_, tag, n, f.cmd); r != kOk) return r;
            step = "evaluate";
            return api.evaluate(kDlss, *token, in, 1, f.cmd);
        });
        if (rc != kOk) {
            log::warn(std::string("DLSS: ") + step + " failed, code " + std::to_string(rc));
            return false;
        }
        if (g().drawn < 90 && ++g().drawn == 90) tried(); // (the card draws these later: what goes wrong there shows some pictures after)
        return true;
    }

private:
    struct Range {
        std::uint32_t mode = kOff;
        Sizes size{};
        [[nodiscard]] bool takes(const UINT w, const UINT h) const {
            if (mode == kOff) return false;
            // (a version that gives no range takes its own size only; a pixel of rounding either way is none)
            const std::uint32_t lo_w = size.min_w ? size.min_w : size.w, lo_h = size.min_h ? size.min_h : size.h;
            const std::uint32_t hi_w = size.max_w ? size.max_w : size.w, hi_h = size.max_h ? size.max_h : size.h;
            return w + 1 >= lo_w && h + 1 >= lo_h && w <= hi_w + 1 && h <= hi_h + 1;
        }
    };
    // The same one for as long as it takes the size: another one starts its history over
    std::uint32_t pick(const UINT w, const UINT h) {
        if (range_[first_].takes(w, h)) return range_[first_].mode;
        for (int i = 0; i < 5; ++i)
            if (range_[i].takes(w, h)) {
                first_ = i;
                return range_[i].mode;
            }
        return kOff;
    }
    static Constants constants(const upscale::Frame& f) {
        Constants c{};
        const float aspect = static_cast<float>(f.window_w) / static_cast<float>((std::max)(1u, f.window_h));
        const XMMATRIX proj = XMMatrixPerspectiveFovLH((std::clamp)(f.fov_y, 0.05f, 3.f), aspect, f.far_m, f.near_m); // (reversed depth)
        const XMMATRIX to_prev = XMLoadFloat4x4(&f.to_previous);
        XMStoreFloat4x4(&c.view_to_clip, proj);
        XMStoreFloat4x4(&c.clip_to_view, XMMatrixInverse(nullptr, proj));
        XMStoreFloat4x4(&c.clip_to_lens, XMMatrixIdentity());
        XMStoreFloat4x4(&c.clip_to_prev, to_prev);
        XMStoreFloat4x4(&c.prev_to_clip, XMMatrixInverse(nullptr, to_prev));
        c.jitter = f.jitter;
        // (motion comes in uv, from this picture to the one before: what a scale of 1 stands for)
        const XMVECTOR fwd = XMVector3Normalize(XMLoadFloat3(&f.forward));
        XMVECTOR right = XMVector3Cross(fwd, XMVectorSet(0.f, 0.f, 1.f, 0.f));
        right = XMVectorGetX(XMVector3LengthSq(right)) > 1e-6f ? XMVector3Normalize(right) : XMVectorSet(1.f, 0.f, 0.f, 0.f);
        XMStoreFloat3(&c.forward, fwd);
        XMStoreFloat3(&c.right, right);
        XMStoreFloat3(&c.up, XMVector3Cross(right, fwd));
        c.near_m = f.near_m;
        c.far_m = f.far_m;
        c.fov = f.fov_y;
        c.aspect = aspect;
        c.reset = f.reset ? 1 : 0;
        return c;
    }
    Viewport view_{};
    Range range_[5];
    int first_ = 0;
};

} // namespace

void set_card(const unsigned vendor, const bool native) {
    g().vendor = vendor;
    g().native_d3d = native;
    g().card_known = true;
}

bool files_missing() {
    static const bool s = [] {
        std::error_code ec;
        for (const wchar_t* f : kFiles)
            if (!std::filesystem::exists(folder() / f, ec)) return true;
        return false;
    }();
    return s && g().vendor == 0x10DE;
}

const char* missing() {
    if (!g().card_known || g().vendor != 0x10DE) return "DLSS necesita una placa NVIDIA RTX.";
    if (!g().native_d3d) return "DLSS sólo funciona con Direct3D 12.";
    if (files_missing())
        return "Falta DLSS (sólo para placas RTX): bajá Streamline de la página de NVIDIA, dejá sl.interposer.dll, sl.common.dll, sl.dlss.dll y nvngx_dlss.dll junto al programa y reiniciá el editor.";
    std::error_code ec;
    static const bool s_fell = std::filesystem::exists(trying(), ec);
    if (s_fell) return "DLSS cerró el editor la última vez. Para volver a probarlo, borrá feditor_dlss.txt de la carpeta del programa y reiniciá el editor.";
    return "";
}

const char* start(ID3D12Device* device, IDXGIAdapter1* adapter, ComPtr<IDXGISwapChain3>& chain) {
    State& s = g();
    if (s.running) return "";
    if (s.ended) return "DLSS vuelve al reiniciar el editor.";
    if (!device || !adapter || !chain) return "DLSS no pudo arrancar en esta PC. El registro dice por qué.";
    std::ofstream(trying()) << "DLSS\n";
    if (const char* no = load(); *no) {
        tried();
        return no;
    }
    const Api& api = s.api;
    const std::wstring dir = folder().wstring();
    const wchar_t* const paths[] = {dir.c_str()};
    const std::uint32_t features[] = {kDlss};
    Preferences p{};
    p.plugin_paths = const_cast<const wchar_t**>(paths);
    p.plugin_path_count = 1;
    p.log = &on_log;
    p.flags = kFlags;
    p.features = features;
    p.feature_count = 1;
    p.engine_version = "1";
    p.project_id = "6b1f0f0e-52a4-4c6b-9a5e-3f0d7c1e8a42"; // (this editor's, made up once)
    DXGI_ADAPTER_DESC1 desc{};
    adapter->GetDesc1(&desc);
    Adapter a{};
    a.luid = reinterpret_cast<std::uint8_t*>(&desc.AdapterLuid);
    a.luid_size = sizeof desc.AdapterLuid;

    bool begun = false;
    const char* step = "slInit";
    IDXGISwapChain* wrapped = chain.Get();
    const int rc = guarded([&] {
        if (const int r = api.init(p, kVersion); r != kOk) return r;
        begun = true;
        step = "slIsFeatureSupported";
        if (const int r = api.supported(kDlss, a); r != kOk) return r;
        step = "slSetD3DDevice";
        if (const int r = api.set_device(device); r != kOk) return r;
        step = "slGetFeatureFunction";
        void* f = nullptr;
        if (const int r = api.function(kDlss, "slDLSSGetOptimalSettings", f); r != kOk || !f) return r != kOk ? r : -2;
        s.api.sizes = reinterpret_cast<decltype(s.api.sizes)>(f);
        f = nullptr;
        if (const int r = api.function(kDlss, "slDLSSSetOptions", f); r != kOk || !f) return r != kOk ? r : -2;
        s.api.options = reinterpret_cast<decltype(s.api.options)>(f);
        step = "slUpgradeInterface";
        return api.upgrade(reinterpret_cast<void**>(&wrapped));
    });
    ComPtr<IDXGISwapChain3> through;
    const bool made = rc == kOk && wrapped && wrapped != chain.Get();
    if (made) {
        (void)wrapped->QueryInterface(IID_PPV_ARGS(through.GetAddressOf()));
        wrapped->Release(); // (it came with a reference of its own)
    }
    if (!through) {
        log::warn(std::string("DLSS not used: ") + step + ", code " + std::to_string(rc));
        if (begun && rc != kFell) (void)guarded([&] { return api.shutdown(); });
        tried();
        return why_not(rc);
    }
    s.native = chain;
    s.device = device;
    chain = through;
    s.running = true;
    s.drawn = 0;
    log::info("DLSS: started (experimental)");
    return "";
}

bool taken(ID3D12Device* device) { return g().running && g().device != device; }

void stop(ID3D12Device* device, ComPtr<IDXGISwapChain3>& chain) {
    State& s = g();
    if (!s.running || s.device != device) return;
    chain = s.native; // (the wrapper goes while its maker is still there)
    s.native.Reset();
    s.running = false;
    s.ended = true;
    s.device = nullptr;
    (void)guarded([&] { return s.api.shutdown(); });
    tried();
}

std::unique_ptr<upscale::Upscaler> make(const UINT scene_w, const UINT scene_h, const UINT window_w, const UINT window_h) {
    if (!g().running) return nullptr;
    auto up = std::make_unique<Dlss>();
    if (up->init(scene_w, scene_h, window_w, window_h)) {
        log::info("DLSS: " + std::to_string(scene_w) + "x" + std::to_string(scene_h) + " -> " + std::to_string(window_w) + "x" + std::to_string(window_h));
        return up;
    }
    log::warn("DLSS: no mode takes " + std::to_string(scene_w) + "x" + std::to_string(scene_h) + " for this window");
    return nullptr;
}

} // namespace omsi::gfx::streamline

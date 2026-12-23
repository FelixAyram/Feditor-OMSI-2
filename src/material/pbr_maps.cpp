#include "omsi/pbr_maps.hpp"

#include "gfx/dx12/dx12_texture.hpp"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace omsi::material {

namespace fs = std::filesystem;

const char* map_suffix(int m) {
    static const char* k[kMapCount] = {"_nn", "_height", "_disp", "_aa", "_rr", "_mm", "_albedo", "_orm"};
    return m >= 0 && m < kMapCount ? k[m] : "";
}

Params guess(const fs::path& texture) {
    std::string n;
    for (const wchar_t c : texture.stem().wstring()) n += c < 128 ? static_cast<char>(std::tolower(static_cast<int>(c))) : '_';
    auto has = [&](std::initializer_list<const char*> w) {
        for (const char* s : w)
            if (n.find(s) != std::string::npos) return true;
        return false;
    };
    Params p;
    if (has({"glas", "glass", "vidrio", "window", "fenster", "scheibe"})) p.roughness = 0.12f, p.relief = 0.5f;
    else if (has({"metal", "chrom", "alu", "stahl", "steel", "blech", "rail", "schiene", "gelaender", "guard"}))
        p.roughness = 0.38f, p.metal = 0.85f, p.relief = 2.f;
    else if (has({"asph", "beton", "concrete", "road", "strasse", "str_"})) p.roughness = 0.88f, p.relief = 3.f;
    else if (has({"brick", "ziegel", "klinker", "pflaster", "stein", "stone", "kopf", "ladrillo"})) p.roughness = 0.92f, p.relief = 5.f;
    else if (has({"gras", "grass", "erde", "sand", "leaf", "laub", "tree", "baum"})) p.roughness = 0.95f, p.relief = 3.f;
    else if (has({"holz", "wood"})) p.roughness = 0.7f, p.relief = 3.f;
    else if (has({"lack", "paint", "plast"})) p.roughness = 0.45f, p.relief = 1.f;
    return p;
}

namespace {

using Plane = std::vector<float>;

// a box blur along both axes, wrapping as the texture does; three make it round
void blur(const Plane& in, Plane& out, int w, int h, int r) {
    r = (std::min)({r, (w - 1) / 2, (h - 1) / 2});
    out = in;
    if (r < 1) return;
    Plane t(in.size());
    const float k = 1.f / static_cast<float>(2 * r + 1);
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < h; ++y) {
            const float* s = &out[static_cast<std::size_t>(y) * w];
            float* d = &t[static_cast<std::size_t>(y) * w];
            double a = 0;
            for (int i = -r; i <= r; ++i) a += s[(i + w) % w];
            for (int x = 0; x < w; ++x) {
                d[x] = static_cast<float>(a) * k;
                a += s[(x + r + 1) % w] - s[(x - r + w) % w];
            }
        }
        std::vector<double> a(static_cast<std::size_t>(w), 0.0);
        for (int i = -r; i <= r; ++i)
            for (int x = 0; x < w; ++x) a[x] += t[static_cast<std::size_t>((i + h) % h) * w + x];
        for (int y = 0; y < h; ++y) {
            const float* add = &t[static_cast<std::size_t>((y + r + 1) % h) * w];
            const float* sub = &t[static_cast<std::size_t>((y - r + h) % h) * w];
            float* d = &out[static_cast<std::size_t>(y) * w];
            for (int x = 0; x < w; ++x) {
                d[x] = static_cast<float>(a[x]) * k;
                a[x] += add[x] - sub[x];
            }
        }
    }
}

bool save_png(const fs::path& dst, int w, int h, const void* px, std::size_t bytes, bool grey16) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> f;
    ComPtr<IWICStream> s;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> fr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(f.GetAddressOf()))) ||
        FAILED(f->CreateStream(s.GetAddressOf())) || FAILED(s->InitializeFromFilename(dst.c_str(), GENERIC_WRITE)) ||
        FAILED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, enc.GetAddressOf())) ||
        FAILED(enc->Initialize(s.Get(), WICBitmapEncoderNoCache)) || FAILED(enc->CreateNewFrame(fr.GetAddressOf(), nullptr)) ||
        FAILED(fr->Initialize(nullptr)) || FAILED(fr->SetSize(static_cast<UINT>(w), static_cast<UINT>(h))))
        return false;
    const WICPixelFormatGUID want = grey16 ? GUID_WICPixelFormat16bppGray : GUID_WICPixelFormat24bppBGR;
    WICPixelFormatGUID fmt = want;
    if (FAILED(fr->SetPixelFormat(&fmt)) || fmt != want) return false;
    const UINT stride = static_cast<UINT>(w) * (grey16 ? 2u : 3u);
    return SUCCEEDED(fr->WritePixels(static_cast<UINT>(h), stride, static_cast<UINT>(bytes),
                                     const_cast<BYTE*>(static_cast<const BYTE*>(px)))) &&
           SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit());
}

std::uint8_t u8(float v) { return static_cast<std::uint8_t>((std::clamp)(v, 0.f, 1.f) * 255.f + 0.5f); }

bool work(Item& it, const std::array<bool, kMapCount>& maps, const fs::path& base, const std::atomic<bool>& stop) {
    const auto img = gfx::dx12::load_image_cpu_rgba(it.texture);
    if (!img || img->width < 2 || img->height < 2) return false;
    const int w = static_cast<int>(img->width), h = static_cast<int>(img->height);
    const std::size_t n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    if (img->rgba.size() < n * 4) return false;
    const auto& prm = it.prm;
    Plane lum(n);
    double mean = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const auto* p = &img->rgba[i * 4];
        lum[i] = (0.30f * p[0] + 0.59f * p[1] + 0.11f * p[2]) / 255.f;
        mean += lum[i];
    }
    mean /= static_cast<double>(n);
    for (std::size_t i = 0; i < n; ++i) // (cut-out parts: flat, not a cliff at every leaf)
        if (img->rgba[i * 4 + 3] < 16) lum[i] = static_cast<float>(mean);
    if (prm.invert)
        for (float& v : lum) v = 1.f - v;
    // height: the picture's grain and shapes without its large stains and shades (those are colour, not relief)
    const int big = (std::max)(8, (std::min)(w, h) / 12);
    Plane fine, mid, wide;
    blur(lum, fine, w, h, 1);
    blur(lum, mid, w, h, (std::max)(2, big / 5));
    blur(lum, wide, w, h, big);
    Plane hgt(n);
    double var = 0;
    for (std::size_t i = 0; i < n; ++i) {
        hgt[i] = 0.35f * (lum[i] - fine[i]) + 0.8f * (fine[i] - mid[i]) + 1.0f * (mid[i] - wide[i]);
        var += static_cast<double>(hgt[i]) * hgt[i];
    }
    const float sd = static_cast<float>(std::sqrt(var / static_cast<double>(n)));
    // (evened out, but a plain texture stays nearly flat instead of its noise blown up)
    const float gain = 0.17f / (std::max)(sd, 0.03f);
    for (float& v : hgt) v = (std::clamp)(0.5f + v * gain, 0.f, 1.f);
    if (stop) return false;

    auto name = [&](int m) {
        fs::path p = base;
        p += map_suffix(m);
        p += L".png";
        return p;
    };
    std::vector<std::uint8_t> out(n * 3);
    auto put = [&](int m) {
        const auto p = name(m);
        if (!save_png(p, w, h, out.data(), out.size(), false)) return false;
        it.temp[static_cast<std::size_t>(m)] = p;
        return true;
    };
    auto grey = [&](int m, const Plane& v) {
        for (std::size_t i = 0; i < n; ++i) out[i * 3] = out[i * 3 + 1] = out[i * 3 + 2] = u8(v[i]);
        return put(m);
    };
    auto grey16 = [&](int m, const Plane& v) {
        std::vector<std::uint16_t> o(n);
        for (std::size_t i = 0; i < n; ++i) o[i] = static_cast<std::uint16_t>((std::clamp)(v[i], 0.f, 1.f) * 65535.f + 0.5f);
        const auto p = name(m);
        if (!save_png(p, w, h, o.data(), n * 2, true)) return false;
        it.temp[static_cast<std::size_t>(m)] = p;
        return true;
    };
    bool ok = true;
    if (maps[kNormal]) {
        const float k = prm.relief * 1.15f;
        for (int y = 0; y < h; ++y) {
            const float* a = &hgt[static_cast<std::size_t>((y + h - 1) % h) * w];
            const float* b = &hgt[static_cast<std::size_t>(y) * w];
            const float* c = &hgt[static_cast<std::size_t>((y + 1) % h) * w];
            for (int x = 0; x < w; ++x) {
                const int l = (x + w - 1) % w, r = (x + 1) % w;
                const float gx = 0.25f * (a[r] - a[l] + 2.f * (b[r] - b[l]) + c[r] - c[l]);
                const float gy = 0.25f * (c[l] - a[l] + 2.f * (c[x] - a[x]) + c[r] - a[r]);
                const float nx = -gx * k, ny = -gy * k; // (Direct3D: green along the picture's rows, down)
                const float inv = 1.f / std::sqrt(nx * nx + ny * ny + 1.f);
                auto* p = &out[(static_cast<std::size_t>(y) * w + x) * 3];
                p[0] = u8(inv * 0.5f + 0.5f);
                p[1] = u8(ny * inv * 0.5f + 0.5f);
                p[2] = u8(nx * inv * 0.5f + 0.5f);
            }
        }
        ok = put(kNormal) && ok;
    }
    if (maps[kHeight]) ok = grey(kHeight, hgt) && ok;
    if (maps[kDisplacement]) {
        Plane d; // (smooth: it moves real vertices)
        blur(hgt, d, w, h, (std::max)(1, big / 10));
        ok = grey16(kDisplacement, d) && ok;
    }
    if (stop) return false;
    Plane ao, rough, metal;
    if (maps[kOcclusion] || maps[kOrm]) {
        // what lies lower than its surroundings, near and far, gets less light
        Plane n1, n2;
        blur(hgt, n1, w, h, (std::max)(1, big / 8));
        blur(hgt, n2, w, h, (std::max)(2, big / 2));
        ao.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            const float c = 1.3f * (std::max)(0.f, n1[i] - hgt[i]) + 1.1f * (std::max)(0.f, n2[i] - hgt[i]);
            ao[i] = 1.f - (std::min)(0.85f, c * 1.6f * prm.occlusion * (0.4f + prm.relief * 0.2f));
        }
    }
    if (maps[kRoughness] || maps[kOrm]) {
        rough.resize(n);
        for (std::size_t i = 0; i < n; ++i) // the hollows hold dirt, what stands out is worn smooth
            rough[i] = (std::clamp)(prm.roughness - (hgt[i] - 0.5f) * 0.45f * (0.25f + prm.roughness * (1.f - prm.roughness) * 3.f), 0.04f, 1.f);
    }
    if (maps[kMetallic] || maps[kOrm]) {
        metal.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            // rust and paint (strong colours, dark hollows) are not bare metal
            const auto* p = &img->rgba[i * 4];
            const float hi = (std::max)({p[0], p[1], p[2]}) / 255.f, lo = (std::min)({p[0], p[1], p[2]}) / 255.f;
            const float sat = hi > 0.02f ? (hi - lo) / hi : 0.f;
            metal[i] = prm.metal * (std::clamp)(1.35f - 2.2f * sat, 0.f, 1.f) * (std::clamp)(0.6f + hgt[i], 0.f, 1.f);
        }
    }
    if (maps[kOcclusion]) ok = grey(kOcclusion, ao) && ok;
    if (maps[kRoughness]) ok = grey(kRoughness, rough) && ok;
    if (maps[kMetallic]) ok = grey(kMetallic, metal) && ok;
    if (maps[kOrm]) {
        for (std::size_t i = 0; i < n; ++i) out[i * 3] = u8(metal[i]), out[i * 3 + 1] = u8(rough[i]), out[i * 3 + 2] = u8(ao[i]);
        ok = put(kOrm) && ok;
    }
    if (maps[kAlbedo]) {
        for (std::size_t i = 0; i < n; ++i) {
            const auto* p = &img->rgba[i * 4];
            const float shade = prm.invert ? 1.f : (std::clamp)(static_cast<float>(mean + 0.05) / (wide[i] + 0.05f), 0.6f, 1.6f);
            const float dip = 1.f + 0.35f * (std::max)(0.f, 0.5f - hgt[i]);
            const float k = (1.f + (shade - 1.f) * 0.7f) * dip / 255.f;
            out[i * 3] = u8(p[2] * k);
            out[i * 3 + 1] = u8(p[1] * k);
            out[i * 3 + 2] = u8(p[0] * k);
        }
        ok = put(kAlbedo) && ok;
    }
    return ok;
}

} // namespace

PbrJob::~PbrJob() {
    cancel();
    discard();
}

void PbrJob::cancel() {
    stop_ = true;
    if (th_.joinable()) th_.join();
    stop_ = false;
}

void PbrJob::start(std::vector<Item> items, std::array<bool, kMapCount> maps, const fs::path& temp_dir) {
    cancel();
    discard();
    {
        std::lock_guard<std::mutex> lk(mu_);
        items_ = std::move(items);
        for (auto& i : items_) i.done = i.failed = false, i.temp = {};
        tmp_ = temp_dir / ("m" + std::to_string(GetTickCount64())); // (a new folder: the previews are cached by path)
    }
    std::error_code ec;
    // (what earlier runs left: closed without an answer, or a picture that could not be deleted. An hour old at least,
    //  another editor may be showing its own)
    for (fs::directory_iterator it(temp_dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        const auto t = fs::last_write_time(it->path(), e2);
        if (!e2 && fs::file_time_type::clock::now() - t > std::chrono::hours(1)) fs::remove_all(it->path(), e2);
    }
    ec.clear();
    fs::create_directories(tmp_, ec);
    total_ =
 static_cast<int>(items_.size());
    done_ = 0;
    running_ = true;
    th_ = std::thread([this, maps] {
        std::atomic<int> next{0};
        // one core left for the editor
        const int nt = (std::clamp)(static_cast<int>(std::thread::hardware_concurrency()) / 2, 1, 6);
        std::vector<std::thread> pool;
        for (int t = 0; t < (std::min)(nt, total_.load()); ++t)
            pool.emplace_back([&] {
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                for (;;) {
                    const int i = next++;
                    if (i >= total_ || stop_) break;
                    Item it;
                    {
                        std::lock_guard<std::mutex> lk(mu_);
                        it = items_[static_cast<std::size_t>(i)];
                    }
                    bool ok = !it.on;
                    if (it.on) try {
                            ok = work(it, maps, tmp_ / (std::to_wstring(i) + L"_" + it.texture.stem().wstring()), stop_);
                        } catch (const std::exception&) {
                            ok = false;
                        }
                    it.done = true;
                    it.failed = !ok;
                    std::lock_guard<std::mutex> lk(mu_);
                    items_[static_cast<std::size_t>(i)] = std::move(it);
                    ++done_;
                }
                if (SUCCEEDED(co)) CoUninitialize();
            });
        for (auto& t : pool) t.join();
        pending_ = !stop_ && file_count() > 0;
        running_ = false;
    });
}

std::vector<Item> PbrJob::items() const {
    std::lock_guard<std::mutex> lk(mu_);
    return items_;
}

int PbrJob::file_count() const {
    std::lock_guard<std::mutex> lk(mu_);
    int n = 0;
    for (const auto& i : items_)
        for (const auto& t : i.temp) n += !t.empty();
    return n;
}

namespace {
fs::path target(const Item& i, int m, const fs::path& dir) {
    return (dir.empty() ? i.texture.parent_path() : dir) / (i.texture.stem().wstring() + fs::path(map_suffix(m)).wstring() + L".png");
}
} // namespace

int PbrJob::existing(const fs::path& dir) const {
    std::lock_guard<std::mutex> lk(mu_);
    std::error_code ec;
    int n = 0;
    for (const auto& i : items_)
        for (int m = 0; m < kMapCount; ++m)
            if (!i.temp[static_cast<std::size_t>(m)].empty() && fs::exists(target(i, m, dir), ec)) ++n;
    return n;
}

int PbrJob::save(const fs::path& dir, bool replace, int& failed) {
    failed = 0;
    int n = 0;
    std::error_code ec;
    if (!dir.empty()) fs::create_directories(dir, ec);
    for (const auto& i : items())
        for (int m = 0; m < kMapCount; ++m) {
            const auto& t = i.temp[static_cast<std::size_t>(m)];
            if (t.empty()) continue;
            const auto dst = target(i, m, dir);
            if (!replace && fs::exists(dst, ec)) continue;
            fs::copy_file(t, dst, fs::copy_options::overwrite_existing, ec);
            if (ec) ++failed;
            else ++n;
        }
    if (failed == 0) discard();
    return n;
}

void PbrJob::discard() {
    if (running_) return;
    std::error_code ec;
    if (!tmp_.empty()) fs::remove_all(tmp_, ec);
    std::lock_guard<std::mutex> lk(mu_);
    for (auto& i : items_) i.temp = {}, i.done = false;
    pending_ = false;
}

} // namespace omsi::material

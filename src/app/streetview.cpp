#include "streetview.hpp"

#include "gfx/dx12/dx12_texture.hpp"
#include "omsi/http_client.hpp"
#include "omsi/logger.hpp"

#include <windows.h>
#include <shellapi.h>
#include <wincodec.h>
#include <wrl/client.h>

#pragma comment(lib, "windowscodecs.lib")

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <regex>
#include <vector>

namespace omsi::app::streetview {
namespace {

constexpr int kZoom = 4;    // 8192 x 4096 for a current panorama (zoom 3 was blurry on a full-screen view)
constexpr int kTile = 512;

std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }

std::filesystem::path cache_dir() {
    std::error_code ec;
    auto d = std::filesystem::temp_directory_path(ec) / "Feditor_streetview";
    std::filesystem::create_directories(d, ec);
    return d;
}

// JPEG bytes -> RGBA8 (WIC, from memory: no temporary file)
bool decode_rgba(const std::vector<std::uint8_t>& bytes, std::vector<std::uint8_t>& out, UINT& w, UINT& h) {
    (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Microsoft::WRL::ComPtr<IWICImagingFactory> f;
    Microsoft::WRL::ComPtr<IWICStream> s;
    Microsoft::WRL::ComPtr<IWICBitmapDecoder> dec;
    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> fr;
    Microsoft::WRL::ComPtr<IWICFormatConverter> cv;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(f.GetAddressOf()))) ||
        FAILED(f->CreateStream(s.GetAddressOf())) ||
        FAILED(s->InitializeFromMemory(const_cast<BYTE*>(bytes.data()), static_cast<DWORD>(bytes.size()))) ||
        FAILED(f->CreateDecoderFromStream(s.Get(), nullptr, WICDecodeMetadataCacheOnLoad, dec.GetAddressOf())) ||
        FAILED(dec->GetFrame(0, fr.GetAddressOf())) || FAILED(f->CreateFormatConverter(cv.GetAddressOf())) ||
        FAILED(cv->Initialize(fr.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.f,
                              WICBitmapPaletteTypeCustom)) ||
        FAILED(cv->GetSize(&w, &h)) || w == 0 || h == 0)
        return false;
    out.resize(static_cast<std::size_t>(w) * h * 4u);
    return SUCCEEDED(cv->CopyPixels(nullptr, w * 4u, static_cast<UINT>(out.size()), out.data()));
}

bool write_bmp24(const std::filesystem::path& p, const std::vector<std::uint8_t>& rgba, int w, int h) {
    const int row = (w * 3 + 3) & ~3;
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(ih);
    fh.bfSize = fh.bfOffBits + static_cast<DWORD>(row) * static_cast<DWORD>(h);
    ih.biSize = sizeof(ih);
    ih.biWidth = w;
    ih.biHeight = h; // bottom-up
    ih.biPlanes = 1;
    ih.biBitCount = 24;
    ih.biCompression = BI_RGB;
    std::ofstream f(p, std::ios::binary);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(&fh), sizeof(fh));
    f.write(reinterpret_cast<const char*>(&ih), sizeof(ih));
    std::vector<std::uint8_t> line(static_cast<std::size_t>(row), 0);
    for (int y = h - 1; y >= 0; --y) {
        const std::uint8_t* s = rgba.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 4u;
        for (int x = 0; x < w; ++x) {
            line[static_cast<std::size_t>(x) * 3 + 0] = s[x * 4 + 2];
            line[static_cast<std::size_t>(x) * 3 + 1] = s[x * 4 + 1];
            line[static_cast<std::size_t>(x) * 3 + 2] = s[x * 4 + 0];
        }
        f.write(reinterpret_cast<const char*>(line.data()), row);
    }
    return static_cast<bool>(f);
}

} // namespace

Loader::~Loader() {
    if (th_.joinable()) th_.join();
}

void Loader::request(double lat, double lon, int radius_m) {
    if (busy_.load()) return; // (one at a time: the caller asks again when this one is done)
    if (th_.joinable()) th_.join();
    busy_ = true;
    const unsigned g = ++gen_;
    th_ = std::thread([this, lat, lon, radius_m, g]() { run(lat, lon, radius_m, g); });
}

bool Loader::take(Pano& out) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!ready_) return false;
    ready_ = false;
    out = pano_;
    return true;
}

std::string Loader::status() const {
    std::lock_guard<std::mutex> lk(mu_);
    return status_;
}

void Loader::run(double lat, double lon, int radius_m, unsigned gen) {
    auto set_status = [&](const std::string& s) {
        std::lock_guard<std::mutex> lk(mu_);
        status_ = s;
    };
    auto finish = [&]() { busy_ = false; };
    try {
        char url[1024];
        std::snprintf(url, sizeof url,
                      "[[\"apiv3\"],[[null,null,%.8f,%.8f],%d],[[null,null,null,null,null,null,null,null,null,null,"
                      "[null,null]],null,null,null,null,null,null,null,[1],null,[[[2,true,2]]]],[[2,6]]]",
                      lat, lon, radius_m);
        // (the search of sk-zk/streetlevel: the older GeoPhotoService.SingleImageSearch GET is turned down)
        set_status("buscando panoramica...");
        const auto r = omsi::http::http_post(
            L"https://maps.googleapis.com/$rpc/google.internal.maps.mapsjs.v1.MapsJsInternalService/SingleImageSearch",
            std::string(url), L"Content-Type: application/json+protobuf\r\n");
        if (r.status != 200 || r.body.empty()) {
            set_status("sin respuesta de Street View (" + std::to_string(r.status) + ")");
            finish();
            return;
        }
        const std::string body(r.body.begin(), r.body.end());
        std::smatch m;
        Pano p;
        if (!std::regex_search(body, m, std::regex(R"(\[2,\"([A-Za-z0-9_\-]{10,})\"\])"))) {
            set_status("no hay Street View cerca de la camara");
            finish();
            return;
        }
        p.id = m[1].str();
        if (std::regex_search(body, m,
                              std::regex(R"(\[\[null,null,(-?[\d.]+),(-?[\d.]+)\],\[([^\]]*)\],\[(-?[\d.]+),)"))) {
            p.lat = std::stod(m[1].str());
            p.lon = std::stod(m[2].str());
            p.heading_deg = std::stod(m[4].str());
        } else {
            p.lat = lat;
            p.lon = lon;
        }
        // the other panoramas the answer lists (the walk links and nearby shots): nearest per 40-degree sector
        {
            const std::regex re(R"(\[2,\"([A-Za-z0-9_\-]{10,})\"\],null,\[\[null,null,(-?[\d.]+),(-?[\d.]+)\])");
            const double mlat = 111320.0, mlon = 111320.0 * std::cos(p.lat * 3.14159265358979 / 180.0);
            for (auto it = std::sregex_iterator(body.begin(), body.end(), re); it != std::sregex_iterator(); ++it) {
                if ((*it)[1].str() == p.id) continue;
                Pano::Link l;
                l.lat = std::stod((*it)[2].str());
                l.lon = std::stod((*it)[3].str());
                const double dx = (l.lon - p.lon) * mlon, dy = (l.lat - p.lat) * mlat;
                l.dist_m = std::sqrt(dx * dx + dy * dy);
                if (l.dist_m < 3.0 || l.dist_m > 40.0) continue;
                l.bearing_deg = std::fmod(std::atan2(dx, dy) * 57.29577951 + 360.0, 360.0);
                bool merged = false;
                for (auto& o : p.links) {
                    double dd = std::fabs(o.bearing_deg - l.bearing_deg);
                    if (dd > 180.0) dd = 360.0 - dd;
                    if (dd < 40.0) {
                        if (l.dist_m < o.dist_m) o = l;
                        merged = true;
                        break;
                    }
                }
                if (!merged) p.links.push_back(l);
            }
        }
        // full-resolution size [height,width]: the zoom-3 image is a quarter of it
        int full_w = 16384, full_h = 8192;
        if (std::regex_search(body, m, std::regex(R"(\[(\d{4,5}),(\d{4,5})\])"))) {
            const int a = std::stoi(m[1].str()), b = std::stoi(m[2].str());
            if (b == 2 * a) {
                full_h = a;
                full_w = b;
            }
        }
        const int shift = 5 - kZoom;
        p.width = (std::max)(kTile, full_w >> shift);
        p.height = (std::max)(kTile / 2, full_h >> shift);
        const int cols = (p.width + kTile - 1) / kTile, rows = (p.height + kTile - 1) / kTile;
        p.image_w = cols * kTile;
        p.image_h = rows * kTile;

        const auto dir = cache_dir();
        p.image = dir / (p.id + "_z" + std::to_string(kZoom) + ".bmp");
        std::error_code ec;
        if (!std::filesystem::exists(p.image, ec)) {
            std::vector<std::uint8_t> img(static_cast<std::size_t>(p.image_w) * static_cast<std::size_t>(p.image_h) * 4u, 0);
            // the tiles on 8 threads (128 of them at zoom 4: one by one it took several seconds)
            std::atomic<int> next{0}, got{0}, done{0};
            const int total = rows * cols;
            auto worker = [&]() {
                (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                for (int k = next++; k < total; k = next++) {
                    if (gen != gen_.load()) return;
                    const int tx = k % cols, ty = k / cols;
                    char turl[512];
                    std::snprintf(turl, sizeof turl,
                                  "https://streetviewpixels-pa.googleapis.com/v1/tile?cb_client=maps_sv.tactile&panoid=%s"
                                  "&x=%d&y=%d&zoom=%d&nbt=1&fover=2",
                                  p.id.c_str(), tx, ty, kZoom);
                    const auto t = omsi::http::http_get(widen(turl));
                    ++done;
                    if (t.status != 200 || t.body.empty()) continue;
                    std::vector<std::uint8_t> px;
                    UINT dw = 0, dh = 0;
                    if (!decode_rgba(t.body, px, dw, dh)) continue;
                    ++got;
                    const int tw = (std::min)(static_cast<int>(dw), kTile);
                    const int th = (std::min)(static_cast<int>(dh), kTile);
                    for (int y = 0; y < th; ++y)
                        std::memcpy(img.data() + (static_cast<std::size_t>(ty * kTile + y) * p.image_w + tx * kTile) * 4u,
                                    px.data() + static_cast<std::size_t>(y) * dw * 4u, static_cast<std::size_t>(tw) * 4u);
                }
            };
            {
                std::vector<std::thread> pool;
                for (int w = 0; w < 8; ++w) pool.emplace_back(worker);
                while (done.load() < total && gen == gen_.load()) {
                    set_status("descargando " + std::to_string(done.load()) + "/" + std::to_string(total));
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
                for (auto& t : pool) t.join();
            }
            if (gen != gen_.load()) {
                finish();
                return;
            }
            if (got.load() == 0 || !write_bmp24(p.image, img, p.image_w, p.image_h)) {
                set_status("no se pudieron bajar las imagenes");
                finish();
                return;
            }
        }
        // decoded here, so the main thread only copies it to the GPU (it read the 100 MB file itself: 360 ms frames)
        set_status("preparando imagen...");
        gfx::dx12::prefetch_texture_cpu_full_res(p.image);
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (gen == gen_.load()) {
                pano_ = p;
                ready_ = true;
            }
            status_ = "panoramica " + p.id.substr(0, 8) + "...";
        }
    } catch (const std::exception& e) {
        set_status(std::string("error: ") + e.what());
    } catch (...) {
        set_status("error");
    }
    finish();
}

void tile_from_latlon(double lat, double lon, int z, double& tx, double& ty) {
    const double n = std::ldexp(1.0, z);
    const double r = lat * 3.14159265358979 / 180.0;
    tx = (lon + 180.0) / 360.0 * n;
    ty = (1.0 - std::log(std::tan(r) + 1.0 / std::cos(r)) / 3.14159265358979) / 2.0 * n;
}

void latlon_from_tile(double tx, double ty, int z, double& lat, double& lon) {
    const double n = std::ldexp(1.0, z);
    lon = tx / n * 360.0 - 180.0;
    lat = std::atan(std::sinh(3.14159265358979 * (1.0 - 2.0 * ty / n))) * 180.0 / 3.14159265358979;
}

namespace {
bool write_png_rgba(const std::filesystem::path& p, std::vector<std::uint8_t> rgba, UINT w, UINT h) {
    // (WIC's PNG encoder takes BGRA only: asked for RGBA it changed the format and nothing was written)
    for (std::size_t i = 0; i + 3 < rgba.size(); i += 4) std::swap(rgba[i], rgba[i + 2]);
    (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Microsoft::WRL::ComPtr<IWICImagingFactory> f;
    Microsoft::WRL::ComPtr<IWICStream> s;
    Microsoft::WRL::ComPtr<IWICBitmapEncoder> enc;
    Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> fr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(f.GetAddressOf()))) ||
        FAILED(f->CreateStream(s.GetAddressOf())) || FAILED(s->InitializeFromFilename(p.c_str(), GENERIC_WRITE)) ||
        FAILED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, enc.GetAddressOf())) ||
        FAILED(enc->Initialize(s.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(enc->CreateNewFrame(fr.GetAddressOf(), nullptr)) || FAILED(fr->Initialize(nullptr)) ||
        FAILED(fr->SetSize(w, h)))
        return false;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(fr->SetPixelFormat(&fmt)) || fmt != GUID_WICPixelFormat32bppBGRA) return false;
    return SUCCEEDED(fr->WritePixels(h, w * 4u, static_cast<UINT>(rgba.size()), const_cast<BYTE*>(rgba.data()))) &&
           SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit());
}
} // namespace

CoverageLoader::~CoverageLoader() {
    if (th_.joinable()) th_.join();
}

bool CoverageLoader::take(Coverage& out) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!ready_) return false;
    ready_ = false;
    out = cov_;
    return true;
}

void CoverageLoader::request(double lat, double lon) {
    if (busy_.load()) return;
    if (th_.joinable()) th_.join();
    busy_ = true;
    th_ = std::thread([this, lat, lon]() {
        try {
            Coverage c;
            double tx = 0, ty = 0;
            tile_from_latlon(lat, lon, c.z, tx, ty);
            c.x0 = static_cast<int>(std::floor(tx)) - 1;
            c.y0 = static_cast<int>(std::floor(ty)) - 1;
            c.image = cache_dir() / ("cov_" + std::to_string(c.z) + "_" + std::to_string(c.x0) + "_" +
                                     std::to_string(c.y0) + ".png");
            std::error_code ec;
            bool ok = std::filesystem::exists(c.image, ec);
            if (!ok) {
                const UINT W = 256u * c.n;
                std::vector<std::uint8_t> img(static_cast<std::size_t>(W) * W * 4u, 0);
                for (int j = 0; j < c.n; ++j)
                    for (int i = 0; i < c.n; ++i) {
                        char url[256];
                        std::snprintf(url, sizeof url,
                                      "https://mts1.googleapis.com/vt?hl=en-US&lyrs=svv|cb_client:apiv3&style=40,18&x=%d&y=%d&z=%d",
                                      c.x0 + i, c.y0 + j, c.z);
                        const auto t = omsi::http::http_get(widen(url));
                        if (t.status != 200 || t.body.empty()) continue;
                        std::vector<std::uint8_t> px;
                        UINT w = 0, h = 0;
                        if (!decode_rgba(t.body, px, w, h) || w < 256 || h < 256) continue;
                        for (UINT y = 0; y < 256; ++y)
                            std::memcpy(img.data() + ((static_cast<std::size_t>(j) * 256 + y) * W + i * 256u) * 4u,
                                        px.data() + static_cast<std::size_t>(y) * w * 4u, 256u * 4u);
                    }
                // (written aside and renamed: a failed write left an empty file that counted as done)
                auto tmp = c.image;
                tmp += ".tmp";
                {
                    std::error_code rec;
                    std::filesystem::remove(tmp, rec);
                }
                ok = write_png_rgba(tmp, std::move(img), W, W);
                if (ok) std::filesystem::rename(tmp, c.image, ec);
                ok = ok && !ec;
            }
            if (ok) {
                std::lock_guard<std::mutex> lk(mu_);
                cov_ = c;
                ready_ = true;
            }
        } catch (...) {
        }
        busy_ = false;
    });
}

void open_in_browser(double lat, double lon, double heading_deg, double pitch_deg) {
    char url[512];
    std::snprintf(url, sizeof url,
                  "https://www.google.com/maps/@?api=1&map_action=pano&viewpoint=%.7f,%.7f&heading=%.1f&pitch=%.1f", lat,
                  lon, heading_deg, pitch_deg);
    ShellExecuteA(nullptr, "open", url, nullptr, nullptr, SW_SHOWNORMAL);
}

} // namespace omsi::app::streetview

// See place_data.hpp.
#include "routegen/place_data.hpp"

#include "../../third_party/miniz/miniz.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <set>

#include "omsi/http_client.hpp"
#include "omsi/logger.hpp"
#include "routegen/json_lite.hpp"

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {

constexpr double kPi_ = 3.14159265358979323846;
constexpr const wchar_t* kUa = L"User-Agent: Feditor (OMSI map editor)\r\n";
// The Lands Department's "Digital Terrain Model" (one GeoTIFF of whole metres, HK1980 grid).
constexpr const wchar_t* kGround = L"https://static.csdi.gov.hk/csdi-webpage/download/common/e9a836d098a3a9ccf55a7f61f69a93e71923c722fb94ddf7b36be83a67b99140";
constexpr int kSide = 128; // a block of it
constexpr char kMark[8] = {'F', '4', 'H', 'K', 'D', 'T', 'M', '1'};

// The river and the bays between Hong Kong and Shenzhen, from west to east: lon, lat.
constexpr std::pair<double, double> kBorder[] = {{113.82, 22.40}, {113.86, 22.42}, {113.95, 22.47}, {114.03, 22.50}, {114.06, 22.515}, {114.09, 22.53}, {114.12, 22.535},
                                                 {114.15, 22.55}, {114.17, 22.56}, {114.22, 22.555}, {114.25, 22.55}, {114.30, 22.56}, {114.45, 22.565}};

// Latitude and longitude to the HK1980 grid: x to the east, y to the north (the Survey and Mapping Office's formulas; the
// two datums are 5.5" and 8.8" apart).
void to_grid(double lat, double lon, double& x, double& y) {
    lat += 5.5 / 3600, lon -= 8.8 / 3600;
    constexpr double a = 6378388, f = 1.0 / 297, e2 = f * (2 - f), rad = kPi_ / 180;
    constexpr double p0 = (22 + 18 / 60.0 + 43.68 / 3600) * rad, l0 = (114 + 10 / 60.0 + 42.80 / 3600) * rad;
    const auto along = [](double q) {
        return a * ((1 - e2 / 4 - 3 * e2 * e2 / 64) * q - 3.0 / 8 * (e2 + e2 * e2 / 4) * std::sin(2 * q) + 15.0 / 256 * e2 * e2 * std::sin(4 * q));
    };
    static const double m0 = along(p0);
    const double p = lat * rad, dl = lon * rad - l0, sn = std::sin(p), cs = std::cos(p), s = 1 - e2 * sn * sn;
    const double nu = a / std::sqrt(s), rho = a * (1 - e2) / std::pow(s, 1.5), t2 = sn * sn / (cs * cs);
    y = 819069.80 + along(p) - m0 + nu * sn * dl * dl / 2 * cs;
    x = 836694.05 + nu * dl * cs * (1 + dl * dl / 6 * cs * cs * (nu / rho - t2));
}

std::uint32_t u32(const char* p) {
    std::uint32_t v = 0;
    std::memcpy(&v, p, 4);
    return v;
}
std::uint16_t u16(const char* p) {
    std::uint16_t v = 0;
    std::memcpy(&v, p, 2);
    return v;
}

// The bytes of a file of a .zip one after another, without the whole of it anywhere (half a gigabyte).
struct Pour {
    std::function<bool(std::uint64_t, const char*, std::size_t)> f;
    static size_t put(void* me, mz_uint64 at, const void* p, size_t n) { return static_cast<Pour*>(me)->f(at, static_cast<const char*>(p), n) ? n : 0; }
};
bool pour(mz_zip_archive& z, mz_uint i, std::function<bool(std::uint64_t, const char*, std::size_t)> f) {
    Pour p{std::move(f)};
    return mz_zip_reader_extract_to_callback(&z, i, &Pour::put, &p, 0) != 0;
}

// The GeoTIFF in the .zip into a file twenty times smaller: 128 x 128 heights a block, each compressed on its own.
bool pack_ground(const fs::path& zip, const fs::path& to, const std::function<bool()>& stop, std::string& err) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, zip.c_str(), L"rb") != 0 || !f) return err = "the ground's file does not open", false;
    mz_zip_archive z{};
    bool ok = false;
    std::vector<std::string> blob;
    int wide = 0, high = 0;
    if (mz_zip_reader_init_cfile(&z, f, 0, 0)) {
        mz_uint which = 0;
        mz_uint64 most = 0;
        for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&z); ++i)
            if (mz_zip_archive_file_stat st{}; mz_zip_reader_file_stat(&z, i, &st) && st.m_uncomp_size > most) most = st.m_uncomp_size, which = i;
        // first what says where things are (at its end), then the blocks
        std::string tail, head;
        std::uint64_t dir = 0;
        ok = most > 1000 && pour(z, which, [&](std::uint64_t at, const char* p, std::size_t n) {
            if (stop()) return false;
            if (head.size() < 8) {
                head.append(p, (std::min)(n, 8 - head.size()));
                if (head.size() < 8) return true;
                dir = u32(&head[4]);
                if (std::memcmp(head.data(), "II*\0", 4) != 0 || dir >= most || most - dir > (64u << 20)) return false;
            }
            if (at + n > dir) {
                const std::size_t skip = at < dir ? static_cast<std::size_t>(dir - at) : 0;
                tail.append(p + skip, n - skip);
            }
            return true;
        });
        std::map<std::uint64_t, int> starts;
        if (ok) {
            const auto in = [&](std::uint64_t at, std::size_t n) { return at >= dir && at - dir + n <= tail.size() ? &tail[static_cast<std::size_t>(at - dir)] : nullptr; };
            std::map<int, std::pair<std::uint32_t, std::uint32_t>> tags; // how many, and the value or where it is
            const char* d = in(dir, 2);
            const int many = d ? u16(d) : 0;
            for (int i = 0; i < many; ++i)
                if (const char* e = in(dir + 2 + 12ull * i, 12)) tags[u16(e)] = {u32(e + 4), u16(e + 2) == 3 && u32(e + 4) == 1 ? u16(e + 8) : u32(e + 8)};
            wide = static_cast<int>(tags[256].second), high = static_cast<int>(tags[257].second);
            const std::size_t count = static_cast<std::size_t>((wide + kSide - 1) / kSide) * static_cast<std::size_t>((high + kSide - 1) / kSide);
            const char* at = in(tags[324].second, count * 4);
            ok = wide > 0 && high > 0 && tags[258].second == 32 && tags[259].second == 1 && tags[322].second == kSide && tags[323].second == kSide && tags[324].first == count && at;
            for (std::size_t i = 0; ok && i < count; ++i) starts[u32(at + i * 4)] = static_cast<int>(i);
            blob.resize(ok ? count : 0);
        }
        if (ok) {
            constexpr std::size_t kWhole = kSide * kSide * 4;
            std::string raw;
            auto next = starts.begin();
            ok = pour(z, which, [&](std::uint64_t at, const char* p, std::size_t n) {
                if (stop()) return false;
                while (n > 0 && next != starts.end()) {
                    const std::uint64_t want = next->first + raw.size();
                    if (at + n <= want) return true;
                    if (at < want) {
                        const auto skip = static_cast<std::size_t>(want - at);
                        p += skip, n -= skip, at += skip;
                    }
                    const std::size_t take = (std::min)(n, kWhole - raw.size());
                    raw.append(p, take);
                    p += take, n -= take, at += take;
                    if (raw.size() < kWhole) return true;
                    std::int16_t v[kSide * kSide];
                    int was = 0;
                    for (int i = 0; i < kSide * kSide; ++i) { // (each as its step from the one before: far smaller)
                        const int h = (std::clamp)(static_cast<int>(u32(&raw[static_cast<std::size_t>(i) * 4])), -400, 2000);
                        v[i] = static_cast<std::int16_t>(h - was);
                        was = h;
                    }
                    mz_ulong size = mz_compressBound(sizeof(v));
                    std::string o(size, '\0');
                    if (mz_compress2(reinterpret_cast<unsigned char*>(o.data()), &size, reinterpret_cast<const unsigned char*>(v), sizeof(v), 6) != MZ_OK) return false;
                    o.resize(size);
                    blob[static_cast<std::size_t>(next->second)] = std::move(o);
                    raw.clear();
                    ++next;
                }
                return true;
            }) && next == starts.end();
        }
        mz_zip_reader_end(&z);
    }
    std::fclose(f);
    if (!ok) return err = stop() ? "stopped" : "the ground's file is not as it was", false;
    fs::path part = to;
    part += L".part";
    std::ofstream o(part, std::ios::binary | std::ios::trunc);
    o.write(kMark, 8);
    const std::int32_t size[2] = {wide, high};
    o.write(reinterpret_cast<const char*>(size), 8);
    std::uint32_t at = static_cast<std::uint32_t>(16 + (blob.size() + 1) * 4);
    for (const auto& b : blob) o.write(reinterpret_cast<const char*>(&at), 4), at += static_cast<std::uint32_t>(b.size());
    o.write(reinterpret_cast<const char*>(&at), 4);
    for (const auto& b : blob) o.write(b.data(), static_cast<std::streamsize>(b.size()));
    o.close();
    std::error_code ec;
    if (o.fail()) return fs::remove(part, ec), err = "the ground's file could not be written", false;
    fs::rename(part, to, ec);
    return ec ? (err = "the ground's file could not be written", false) : true;
}

std::string bytes_of(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

bool in_hong_kong(double lat, double lon) {
    if (lat < 22.13 || lon < kBorder[0].first || lon >= kBorder[std::size(kBorder) - 1].first) return false;
    std::size_t i = 1;
    while (kBorder[i].first <= lon) ++i;
    const auto [x0, y0] = kBorder[i - 1];
    const auto [x1, y1] = kBorder[i];
    return lat < y0 + (y1 - y0) * (lon - x0) / (x1 - x0);
}

std::string place_code(double lat, double lon, const std::string& cc) {
    if (!cc.empty() && cc != "cn") return cc;
    if (in_hong_kong(lat, lon)) return "hk";
    // (the peninsula and, south of 22.165, Taipa and Coloane, with Hengqin right beside them)
    if (lat > 22.105 && lat < 22.2155 && lon < 113.60 && lon > (lat < 22.165 ? 113.546 : 113.5325)) return "mo";
    return cc;
}

bool left_side(const std::string& code) {
    static const std::set<std::string> kLeft = {"gb", "ie", "au", "nz", "jp", "in", "za", "cy", "mt", "hk", "my", "sg", "th", "id", "ke", "lk", "pk", "bd", "jm", "tt", "gy",
                                                "sr", "zw", "zm", "na", "bw", "mz", "mo", "np", "bt", "bn", "tl", "pg", "fj", "ug", "tz", "mw", "ls", "sz", "mu", "sc", "im",
                                                "je", "gg", "bb", "bs", "lc", "vc", "gd", "ag", "dm", "kn", "ky", "vg", "vi", "bm", "fk", "sh", "ai", "ms", "tc", "ws", "to",
                                                "sb", "ki", "tv", "nr", "ck", "nu", "mv"};
    return kLeft.count(code) > 0;
}

HongKongGround::HongKongGround() = default;
HongKongGround::~HongKongGround() {
    for (std::size_t i = 0; made_ && i + 1 < from_.size(); ++i) delete[] made_[i].load();
}

bool HongKongGround::load(const fs::path& cache, const std::function<bool()>& stop, std::string& err) {
    static std::mutex one; // (two at once: one fetches it)
    std::lock_guard<std::mutex> lk(one);
    std::error_code ec;
    fs::create_directories(cache, ec);
    const fs::path kept = cache / "hong_kong_5m.f4h", zip = cache / "hong_kong_5m.zip";
    const auto read = [&] {
        file_ = bytes_of(kept);
        if (file_.size() < 24 || std::memcmp(file_.data(), kMark, 8) != 0) return false;
        wide_ = static_cast<int>(u32(&file_[8])), high_ = static_cast<int>(u32(&file_[12]));
        if (wide_ < 1 || high_ < 1 || wide_ > 100000 || high_ > 100000) return false;
        across_ = (wide_ + kSide - 1) / kSide;
        const std::size_t n = static_cast<std::size_t>(across_) * static_cast<std::size_t>((high_ + kSide - 1) / kSide);
        if (file_.size() < 16 + (n + 1) * 4) return false;
        from_.resize(n + 1);
        std::memcpy(from_.data(), &file_[16], (n + 1) * 4);
        if (from_[n] != file_.size() || !std::is_sorted(from_.begin(), from_.end())) return false;
        made_ = std::make_unique<std::atomic<const std::int16_t*>[]>(n);
        return true;
    };
    if (read()) return true;
    bool got = false;
    for (int k = 0; k < 2 && !got && !stop(); ++k) {
        const auto r = http::http_get_file(kGround, zip, [&](std::uint64_t, std::uint64_t) { return !stop(); });
        got = r.status == 200 && r.error.empty();
        if (!got) err = r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error;
    }
    const bool ok = got && pack_ground(zip, kept, stop, err) && read();
    fs::remove(zip, ec);
    if (!ok) file_.clear(), from_.clear(), made_.reset();
    return ok;
}

const std::int16_t* HongKongGround::block(int i) const {
    auto& slot = made_[static_cast<std::size_t>(i)];
    if (const auto* p = slot.load(std::memory_order_acquire)) return p;
    std::lock_guard<std::mutex> lk(mu_);
    if (const auto* p = slot.load(std::memory_order_acquire)) return p;
    auto* v = new std::int16_t[kSide * kSide]();
    mz_ulong size = kSide * kSide * 2;
    const auto a = from_[static_cast<std::size_t>(i)], b = from_[static_cast<std::size_t>(i) + 1];
    if (mz_uncompress(reinterpret_cast<unsigned char*>(v), &size, reinterpret_cast<const unsigned char*>(&file_[a]), b - a) != MZ_OK) std::fill(v, v + kSide * kSide, std::int16_t{0});
    for (int k = 1; k < kSide * kSide; ++k) v[k] = static_cast<std::int16_t>(v[k] + v[k - 1]);
    slot.store(v, std::memory_order_release);
    return v;
}

double HongKongGround::at(double lat, double lon) const {
    constexpr double none = std::numeric_limits<double>::quiet_NaN();
    if (from_.empty() || !in_hong_kong(lat, lon)) return none;
    double x = 0, y = 0;
    to_grid(lat, lon, x, y);
    const double fx = (x - 800000) / 5, fy = (848000 - y) / 5; // (the middle of its first cell)
    const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
    if (ix < 0 || iy < 0 || ix + 1 >= wide_ || iy + 1 >= high_) return none;
    const auto one = [&](int cx, int cy) { return static_cast<double>(block(cy / kSide * across_ + cx / kSide)[cy % kSide * kSide + cx % kSide]); };
    const double ax = fx - ix, ay = fy - iy;
    return (one(ix, iy) * (1 - ax) + one(ix + 1, iy) * ax) * (1 - ay) + (one(ix, iy + 1) * (1 - ax) + one(ix + 1, iy + 1) * ax) * ay;
}

// ---- the buildings ----

namespace {


struct Block {
    std::uint64_t id = 0;
    double low = 0, high = 0;
    int floors = 0;
    std::string what; // "Tower", "Podium", "Open-sided Structure", "Temporary Structure"
    std::vector<LatLon> ring;
    double size = 0;
};

double size_of(const std::vector<LatLon>& r) { // (in squares of a degree: only to compare)
    double s = 0;
    for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++) s += r[j].second * r[i].first - r[i].second * r[j].first;
    return std::fabs(s) / 2;
}
bool holds(const std::vector<LatLon>& r, const LatLon& q) {
    bool in = false;
    for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
        if ((r[i].first > q.first) != (r[j].first > q.first) &&
            q.second < (r[j].second - r[i].second) * (q.first - r[i].first) / (r[j].first - r[i].first) + r[i].second)
            in = !in;
    return in;
}

bool read_blocks(const std::string& t, std::vector<Block>& out, bool& more) {
    Json r{t.data(), t.data() + t.size()};
    bool any = false;
    more = false;
    r.object([&](const std::string& k) {
        if (k == "exceededTransferLimit") {
            more = r.eat('t');
            return r.skip();
        }
        if (k != "features") return r.skip();
        any = true;
        r.array([&] {
            Block b;
            r.object([&](const std::string& f) {
                if (f == "attributes")
                    r.object([&](const std::string& a) {
                        if (a == "BaseHeight") b.low = r.number();
                        else if (a == "TopHeight") b.high = r.number();
                        else if (a == "Storeys") b.floors = static_cast<int>(r.number());
                        else if (a == "OBJECTID") b.id = static_cast<std::uint64_t>(r.number());
                        else if (a == "BuildingBlockType") {
                            if (r.eat('"')) --r.p, b.what = r.text();
                            else r.skip();
                        } else r.skip();
                    });
                else if (f == "geometry")
                    r.object([&](const std::string& g) {
                        if (g != "rings") return r.skip();
                        r.array([&] {
                            std::vector<LatLon> one;
                            r.array([&] {
                                double v[2]{};
                                int n = 0;
                                r.array([&] { const double q = r.number(); if (n < 2) v[n++] = q; });
                                one.push_back({v[1], v[0]});
                            });
                            if (one.size() > 1 && one.front() == one.back()) one.pop_back();
                            if (one.size() < 3) return;
                            if (const double s = size_of(one); s > b.size) b.size = s, b.ring = std::move(one); // (the rest are courtyards)
                        });
                    });
                else r.skip();
            });
            if (!b.ring.empty()) out.push_back(std::move(b));
        });
    });
    return any && !r.bad;
}

} // namespace

bool hong_kong_buildings(const std::vector<Box>& boxes, const fs::path& cache, const std::function<bool()>& stop, std::vector<Footprint>& out, std::string& err) {
    constexpr double kCell = 0.01;
    std::set<std::pair<int, int>> want;
    for (const auto& b : boxes)
        for (int y = static_cast<int>(std::floor(b.s / kCell)); y <= static_cast<int>(std::floor(b.n / kCell)); ++y)
            for (int x = static_cast<int>(std::floor(b.w / kCell)); x <= static_cast<int>(std::floor(b.e / kCell)); ++x)
                if (in_hong_kong((y + 0.5) * kCell, (x + 0.5) * kCell)) want.insert({y, x});
    if (want.empty()) return err = "none of it is in Hong Kong", false;
    const fs::path dir = cache / "hong_kong";
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::map<std::uint64_t, Block> all; // (one that reaches into two squares is in both)
    for (const auto& [y, x] : want) {
        bool more = true;
        for (int page = 0; more && page < 20; ++page) {
            if (stop()) return err = "stopped", false;
            const fs::path f = dir / ("casas_" + std::to_string(y) + "_" + std::to_string(x) + "_" + std::to_string(page) + ".json");
            std::vector<Block> v;
            const auto day = fs::last_write_time(f, ec);
            const bool fresh = !ec && fs::file_time_type::clock::now() - day < std::chrono::hours(24 * 90);
            bool ok = fresh && read_blocks(bytes_of(f), v, more);
            for (int k = 0; !ok && k < 3 && !stop(); ++k) {
                char u[700];
                std::snprintf(u, sizeof(u),
                              "https://portal.csdi.gov.hk/server/rest/services/common/landsd_rcd_1637211194312_35158/MapServer/0/query?where=1%%3D1&geometry=%.2f,%.2f,%.2f,%.2f"
                              "&geometryType=esriGeometryEnvelope&inSR=4326&outSR=4326&spatialRel=esriSpatialRelIntersects&outFields=BaseHeight,TopHeight,Storeys,BuildingBlockType,OBJECTID"
                              "&orderByFields=OBJECTID&returnGeometry=true&geometryPrecision=7&resultOffset=%d&resultRecordCount=3000&f=json",
                              x * kCell, y * kCell, (x + 1) * kCell, (y + 1) * kCell, page * 3000);
                const std::string us = u;
                const auto r = http::http_get(std::wstring(us.begin(), us.end()), kUa);
                const std::string t(r.body.begin(), r.body.end());
                v.clear();
                ok = r.status == 200 && read_blocks(t, v, more);
                if (ok) std::ofstream(f, std::ios::binary | std::ios::trunc).write(t.data(), static_cast<std::streamsize>(t.size()));
                else err = "HTTP " + std::to_string(r.status);
            }
            if (!ok) ok = read_blocks(bytes_of(f), v, more); // (an old one is better than none)
            if (!ok) return false;
            for (auto& b : v) all.try_emplace(b.id, std::move(b));
        }
    }
    err.clear();
    std::vector<const Block*> podium;
    for (const auto& [id, b] : all)
        if (b.what == "Podium") podium.push_back(&b);
    std::vector<std::pair<double, Footprint>> v;
    for (const auto& [id, b] : all) {
        if (b.what == "Open-sided Structure" || b.what == "Temporary Structure") continue;
        Footprint f;
        f.key = 0x4848000000000000ull ^ (id << 8);
        double low = b.low;
        if (b.what == "Tower") { // (out of a podium's roof: its walls go down to where the podium stands)
            LatLon c{};
            for (const auto& q : b.ring) c.first += q.first / static_cast<double>(b.ring.size()), c.second += q.second / static_cast<double>(b.ring.size());
            for (const auto* o : podium)
                if (o->low < low && o->size > b.size && holds(o->ring, c)) low = o->low;
            f.group = "tower";
        }
        f.height = b.high > low + 2 && low > -50 ? (std::min)(b.high - low, 600.0) : 0;
        f.floors = b.floors > 0 && b.floors < 150 && low == b.low ? b.floors : 0;
        f.kind = "yes";
        f.outer = b.ring;
        v.emplace_back(b.size, std::move(f));
    }
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second.key < b.second.key; }); // (the largest first: a building of the map takes its height from what covers it)
    for (auto& [s, f] : v) out.push_back(std::move(f));
    log::info("routegen: Hong Kong's own buildings: " + std::to_string(out.size()));
    return !out.empty();
}

} // namespace omsi::routegen

#include "omsi/utf8_win32.hpp"
#include "omsi/disk_stats.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "gfx/dx12/texture/internal.hpp"
#include "gfx/dx12/common/dx12_common.hpp"
#include "gfx/dx12/dx12_helpers.hpp"
#include "omsi/job_system.hpp"
#include "omsi/logger.hpp"

#include <deque>
#include <objbase.h>

#include <atomic>
#include <chrono>
#include <execution>
#include "omsi/quiet_parallel.hpp"
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace omsi::gfx::dx12 {
namespace {
std::atomic<VirtualFileExists> g_vfs_exists{nullptr};
std::atomic<VirtualFileRead> g_vfs_read{nullptr};
// Files of a zip (BeamNG) read by a worker, until their texture goes up: out of a level of many GB one takes seconds.
struct VirtualRead {
    bool done = false;
    std::vector<std::uint8_t> bytes; // empty: it could not be read
};
std::mutex g_virtual_mu;
std::unordered_map<std::string, VirtualRead> g_virtual_read;
std::size_t g_virtual_bytes = 0;
constexpr std::size_t kVirtualCap = 384ull << 20;
int g_virtual_reading = 0; // (two at a time and after everything else: the workers also bring the models and the ground)

std::mutex g_cpu_tex_mu;
std::unordered_set<std::string> g_reading; // files the prefetch workers have in their hands (g_cpu_tex_mu)
std::unordered_map<std::string, bool> g_asked; // files given to a worker by texture_state; whether they came (g_cpu_tex_mu)
std::unordered_map<std::string, std::chrono::steady_clock::time_point> g_unreadable; // those nothing came of (g_cpu_tex_mu)
std::unordered_set<std::string> g_on_card; // note_on_card (g_cpu_tex_mu)
thread_local bool t_read_on_card = false;  // (this worker was asked for this very file: read, on the card or not)
std::unordered_map<std::string, std::shared_ptr<CpuRgbaImage>> g_cpu_tex;
// Full mip chains built on prefetch workers (dilate + box filter moved off the UI thread).
std::unordered_map<std::string, std::shared_ptr<const texture_detail::RgbaMipChain>> g_mip_tex;
std::unordered_map<std::string, std::shared_ptr<std::vector<std::uint8_t>>> g_raw_tex;
std::size_t g_raw_tex_bytes = 0;
// Mip chains that wait in RAM (small ones, or no room in upload memory): their bytes, and their keys oldest first.
std::size_t g_mip_ram_bytes = 0;
std::deque<std::string> g_mip_ram_order;
constexpr std::size_t kMipRamCap = 256ull << 20;
std::deque<std::string> g_staged_order; // keys of g_mip_tex whose levels wait in upload memory, oldest first
std::deque<std::string> g_raw_order; // keys in the order they came (the oldest go first when full)
constexpr std::size_t kRawTexCap = 384ull << 20;

std::string cpu_tex_key(const std::filesystem::path& path) {
    // path_text: path::string() throws on non-ANSI names (that terminated worker threads).
    return texture_detail::lower_ascii(omsi::path_text(path.lexically_normal()));
}
// the key of the .dds beside it, which is taken in its place where there is one
std::string cpu_tex_key_dds(const std::filesystem::path& path) {
    return texture_detail::iequals_ext(path, L".dds") ? cpu_tex_key(path)
                                                      : cpu_tex_key(path.parent_path() / (path.stem().wstring() + L".dds"));
}
std::size_t ram_bytes_of(const texture_detail::RgbaMipChain& c) {
    std::size_t n = 0;
    for (const auto& m : c.mips) n += m.size();
    return n;
}
// (g_cpu_tex_mu held) a file that was asked for has come
void came(const std::string& key) {
    if (const auto it = g_asked.find(key); it != g_asked.end()) it->second = true;
    if (!g_unreadable.empty()) g_unreadable.erase(key);
}

} // namespace

void set_virtual_file_provider(VirtualFileExists exists, VirtualFileRead read) {
    g_vfs_exists.store(exists);
    g_vfs_read.store(read);
    std::lock_guard<std::mutex> lk(g_virtual_mu); // (those of the level before)
    std::erase_if(g_virtual_read, [](const auto& r) { return r.second.done; });
    g_virtual_bytes = 0;
}

bool is_virtual_path(const std::filesystem::path& p) {
    const auto& n = p.native();
    return n.size() > 4 && (n[0] == L'v' || n[0] == L'V') && (n[1] == L'f' || n[1] == L'F') &&
           (n[2] == L's' || n[2] == L'S') && n[3] == L':';
}

namespace texture_detail {

bool virtual_path_exists(const std::filesystem::path& path) {
    const std::string v = path.generic_string().substr(4);
    if (const VirtualFileExists ex = g_vfs_exists.load()) return ex(v);
    std::vector<std::uint8_t> tmp;
    const VirtualFileRead rd = g_vfs_read.load();
    return rd && rd(v, tmp);
}

std::filesystem::path night_texture_of(const std::filesystem::path& tp) {
    if (tp.empty() || is_virtual_path(tp)) return {};
    struct Known {
        std::filesystem::path night;
        std::chrono::steady_clock::time_point at;
    };
    static std::mutex mu;
    static std::unordered_map<std::wstring, Known> known;
    const bool keep = !omsi::vfs::active(); // (co-op: files come and go in RAM)
    if (keep) {
        std::lock_guard<std::mutex> lk(mu);
        // (one that has none is asked about again now and then: out of the folders' listings. Seldom on the main thread: with
        //  the disk busy that look took 262 ms)
        const bool on_main = std::this_thread::get_id() == omsi::disk_stats::g_main_thread;
        if (const auto it = known.find(tp.native());
            it != known.end() && (!it->second.night.empty() || std::chrono::steady_clock::now() - it->second.at < std::chrono::seconds(on_main ? 300 : 10)))
            return it->second.night;
    }
    const auto night_dir = tp.parent_path() / L"night";
    auto night = night_dir / tp.filename();
    if (!listed_exists(night)) night = night_dir / (tp.stem().wstring() + L".dds");
    // (the .sco may name the .bmp while the folder holds the .dds, or the other way round)
    if (!listed_exists(night)) night = night_dir / (tp.stem().wstring() + L".bmp");
    if (!listed_exists(night)) night.clear();
    if (keep) {
        std::lock_guard<std::mutex> lk(mu);
        known[tp.native()] = {night, std::chrono::steady_clock::now()};
    }
    return night;
}

std::shared_ptr<const CpuRgbaImage> cpu_texture_cache_take(const std::filesystem::path& path) {
    std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
    const auto it = g_cpu_tex.find(cpu_tex_key(path));
    if (it == g_cpu_tex.end()) return nullptr;
    auto img = it->second;
    g_cpu_tex.erase(it);
    return img;
}

void cpu_texture_cache_put(const std::filesystem::path& path, CpuRgbaImage image) {
    if (image.rgba.empty() || image.width == 0 || image.height == 0) return;
    std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
    g_cpu_tex[cpu_tex_key(path)] = std::make_shared<CpuRgbaImage>(std::move(image));
}

std::shared_ptr<const RgbaMipChain> cpu_mip_cache_take(const std::filesystem::path& path) {
    std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
    const auto it = g_mip_tex.find(cpu_tex_key(path));
    if (it == g_mip_tex.end()) return nullptr;
    auto chain = it->second;
    g_mip_ram_bytes -= ram_bytes_of(*chain);
    g_mip_tex.erase(it);
    return chain;
}

void note_on_card(const std::filesystem::path& path) {
    if (path.empty() || is_virtual_path(path)) return;
    auto a = cpu_tex_key(path), b = cpu_tex_key_dds(path);
    std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
    g_on_card.insert(std::move(b));
    g_on_card.insert(std::move(a));
}

void forget_on_card() {
    std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
    g_on_card.clear();
}

bool texture_being_read(const std::filesystem::path& path) {
    std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
    if (g_reading.empty() && g_asked.empty()) return false;
    const auto busy = [](const std::string& k) { return g_reading.count(k) > 0 || g_asked.count(k) > 0; };
    return busy(cpu_tex_key(path)) || (!iequals_ext(path, L".dds") && busy(cpu_tex_key_dds(path)));
}

TexState texture_state(const std::filesystem::path& path, const bool ask, const bool soon) {
    if (path.empty()) return TexState::unreadable;
    if (is_virtual_path(path)) {
        const VirtualFileRead rd = g_vfs_read.load();
        if (!rd) return TexState::ready;
        const std::string v = path.generic_string().substr(4);
        {
            std::lock_guard<std::mutex> lk(g_virtual_mu);
            if (const auto it = g_virtual_read.find(v); it != g_virtual_read.end()) return it->second.done ? TexState::ready : TexState::coming;
            if (!ask) return TexState::unasked;
            if (g_virtual_bytes > kVirtualCap || g_virtual_reading >= 2) return TexState::coming; // (asked again next frame)
            ++g_virtual_reading;
            g_virtual_read.emplace(v, VirtualRead{});
        }
        omsi::JobSystem::global().submit(
            [v, rd] {
                std::vector<std::uint8_t> b;
                try {
                    if (!rd(v, b)) b.clear();
                } catch (...) {
                    b.clear();
                }
                std::lock_guard<std::mutex> lk(g_virtual_mu);
                auto& r = g_virtual_read[v];
                g_virtual_bytes += b.size();
                r.bytes = std::move(b), r.done = true;
                --g_virtual_reading;
            },
            omsi::JobSystem::Priority::Low);
        return TexState::coming;
    }
    const std::string key = cpu_tex_key(path), key_dds = cpu_tex_key_dds(path);
    {
        std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
        for (const auto* k : {&key, &key_dds})
            if (g_mip_tex.count(*k) || g_raw_tex.count(*k)) return TexState::ready;
        for (const auto* k : {&key, &key_dds})
            if (g_reading.count(*k) || g_asked.count(*k)) return TexState::coming;
        if (const auto it = g_unreadable.find(key);
            it != g_unreadable.end() && std::chrono::steady_clock::now() - it->second < std::chrono::seconds(30))
            return TexState::unreadable;
        if (!ask) return TexState::unasked;
        g_asked.emplace(key, false);
        g_asked.emplace(key_dds, false);
    }
    omsi::JobSystem::global().submit(
        [path, key, key_dds]() {
            t_read_on_card = true;
            try {
                prefetch_textures_cpu({path});
            } catch (...) {
            }
            t_read_on_card = false;
            std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
            bool got = false;
            for (const auto* k : {&key, &key_dds}) {
                if (const auto it = g_asked.find(*k); it != g_asked.end()) {
                    got |= it->second;
                    g_asked.erase(it);
                }
                got |= g_reading.count(*k) > 0; // (another worker is still at it)
            }
            if (!got) g_unreadable[key] = std::chrono::steady_clock::now();
        },
        soon ? omsi::JobSystem::Priority::High : omsi::JobSystem::Priority::Low);
    return TexState::coming;
}

void cpu_mip_cache_put(const std::filesystem::path& path, RgbaMipChain chain) {
    if (chain.levels == 0 || (chain.mips.empty() && !chain.staged)) return;
    std::vector<std::shared_ptr<const RgbaMipChain>> was; // (freed after the lock is released)
    const std::string key = cpu_tex_key(path);
    const std::size_t bytes = ram_bytes_of(chain);
    std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
    if (chain.staged) g_staged_order.push_back(key);
    const auto drop = [&](const std::string& k) {
        const auto it = g_mip_tex.find(k);
        if (it == g_mip_tex.end()) return;
        g_mip_ram_bytes -= ram_bytes_of(*it->second);
        was.push_back(std::move(it->second));
        g_mip_tex.erase(it);
    };
    drop(key);
    if (bytes > 0) {
        // (full: the oldest nobody came for go. Whoever wants one after all has it read again: texture_state)
        while (g_mip_ram_bytes + bytes > kMipRamCap && !g_mip_ram_order.empty()) {
            const std::string old = std::move(g_mip_ram_order.front());
            g_mip_ram_order.pop_front();
            if (const auto it = g_mip_tex.find(old); it != g_mip_tex.end() && !it->second->staged) drop(old);
        }
        g_mip_ram_order.push_back(key);
        if (g_mip_ram_order.size() > 65536) g_mip_ram_order.pop_front(); // (keys of those taken long ago)
        g_mip_ram_bytes += bytes;
    }
    g_mip_tex[key] = std::make_shared<const RgbaMipChain>(std::move(chain));
    came(key);
}

bool drop_oldest_staged() {
    std::shared_ptr<const RgbaMipChain> gone; // (freed after the lock is released)
    std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
    while (!g_staged_order.empty()) {
        const auto it = g_mip_tex.find(g_staged_order.front());
        g_staged_order.pop_front();
        if (it == g_mip_tex.end() || !it->second->staged) continue; // (went up already)
        if (std::chrono::steady_clock::now() - it->second->staged->since < std::chrono::seconds(20)) {
            g_staged_order.push_front(it->first);
            return false;
        }
        gone = std::move(it->second);
        g_mip_tex.erase(it);
        return true;
    }
    return false;
}

void cpu_texture_cache_invalidate(const std::filesystem::path& path) {
    std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
    auto drop = [](const std::filesystem::path& p) {
        if (const auto mit = g_mip_tex.find(cpu_tex_key(p)); mit != g_mip_tex.end()) {
            g_mip_ram_bytes -= ram_bytes_of(*mit->second);
            g_mip_tex.erase(mit);
        }
        g_unreadable.erase(cpu_tex_key(p));
        g_on_card.erase(cpu_tex_key(p));
        g_cpu_tex.erase(cpu_tex_key(p));
        const auto it = g_raw_tex.find(cpu_tex_key(p));
        if (it != g_raw_tex.end()) {
            g_raw_tex_bytes -= it->second->size();
            g_raw_tex.erase(it);
        }
    };
    drop(path);
    // load_texture_file prefers <stem>.dds, so the cached image may live under the .dds key
    // (invalidating only the original name re-uploaded the stale pixels after a quality change).
    if (!iequals_ext(path, L".dds")) drop(path.parent_path() / (path.stem().wstring() + L".dds"));
}

std::shared_ptr<const std::vector<std::uint8_t>> raw_file_cache_take(const std::filesystem::path& path) {
    std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
    const auto it = g_raw_tex.find(cpu_tex_key(path));
    if (it == g_raw_tex.end()) return nullptr;
    auto b = it->second;
    g_raw_tex_bytes -= b->size();
    g_raw_tex.erase(it);
    return b;
}

void raw_file_cache_put(const std::filesystem::path& path, std::vector<std::uint8_t> bytes) {
    if (bytes.empty()) return;
    decltype(g_raw_tex) dropped; // freed after the lock is released (up to 384 MB)
    std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
    if (bytes.size() > kRawTexCap / 4) return;
    // Full: the oldest entries go (never taken - their textures went up some other way), one by one. Emptied
    // whole, the files the workers had just read for the objects streaming in went too, and the main thread
    // read them again off the disk while creating those objects (90-180 ms hitches on an HDD at 100 km/h).
    std::vector<std::shared_ptr<std::vector<std::uint8_t>>> freed; // (freed after the lock is released)
    while (g_raw_tex_bytes + bytes.size() > kRawTexCap && !g_raw_order.empty()) {
        const auto it = g_raw_tex.find(g_raw_order.front());
        g_raw_order.pop_front();
        if (it == g_raw_tex.end()) continue; // (taken already)
        g_raw_tex_bytes -= it->second->size();
        freed.push_back(std::move(it->second));
        g_raw_tex.erase(it);
    }
    if (g_raw_tex_bytes + bytes.size() > kRawTexCap) {
        dropped.swap(g_raw_tex);
        g_raw_tex_bytes = 0;
        g_raw_order.clear();
    }
    auto key = cpu_tex_key(path);
    if (const auto old_it = g_raw_tex.find(key); old_it != g_raw_tex.end()) g_raw_tex_bytes -= old_it->second->size();
    g_raw_tex_bytes += bytes.size();
    came(key);
    g_raw_order.push_back(key);
    if (g_raw_order.size() > 65536) g_raw_order.pop_front(); // (stale keys of taken entries)
    g_raw_tex[std::move(key)] = std::make_shared<std::vector<std::uint8_t>>(std::move(bytes));
}

bool read_file_bytes(const std::filesystem::path& path, std::vector<std::uint8_t>& out) {
    if (is_virtual_path(path)) {
        const VirtualFileRead rd = g_vfs_read.load();
        const std::string v = path.generic_string().substr(4);
        {
            std::lock_guard<std::mutex> lk(g_virtual_mu);
            if (const auto it = g_virtual_read.find(v); it != g_virtual_read.end() && it->second.done) {
                g_virtual_bytes -= it->second.bytes.size();
                out = std::move(it->second.bytes);
                g_virtual_read.erase(it);
                if (!out.empty()) return true;
            }
        }
        return rd && rd(v, out) && !out.empty();
    }
    if (const auto ram = omsi::vfs::get(path)) {
        out.assign(ram->begin(), ram->end());
        return !out.empty();
    }
    omsi::disk_stats::Timer disk_t(omsi::disk_stats::Texture, path);
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    const auto n = static_cast<std::streamoff>(f.tellg());
    disk_t.bytes = n > 0 ? static_cast<std::uint64_t>(n) : 0u;
    if (n <= 0) return false;
    out.resize(static_cast<std::size_t>(n));
    f.seekg(0);
    f.read(reinterpret_cast<char*>(out.data()), n);
    return static_cast<bool>(f);
}

} // namespace texture_detail

Dx12Texture load_texture_file(ID3D12Device* device, ID3D12GraphicsCommandList* cmd_list,
                              const D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu,
                              const D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu, const std::filesystem::path& path) {
    Dx12Texture out{};
    if (!device || !cmd_list || path.empty()) return out;
    const TextureOf of(path);

    // What a worker has read goes up as it is: whether the file is there, and what it is by its first bytes, was asked
    // of the disk before - a seek each on the main thread for a texture already in memory.
    const auto take_ready = [&](const std::filesystem::path& p) -> Dx12Texture {
        if (is_virtual_path(p)) return {};
        try {
            if (const auto chain = texture_detail::cpu_mip_cache_take(p))
                return texture_detail::upload_rgba_mip_chain(device, cmd_list, srv_cpu, srv_gpu, *chain);
            bool raw = false;
            {
                std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
                raw = g_raw_tex.count(cpu_tex_key(p)) > 0;
            }
            if (raw) return load_texture_dds(device, cmd_list, srv_cpu, srv_gpu, p);
        } catch (...) {
        }
        return {};
    };
    auto load_one = [&](const std::filesystem::path& p) -> Dx12Texture {
        try {
            const texture_detail::MainDiskWatch watch("texture", p);
            if (!texture_detail::path_exists(p)) return {};
            if (!is_virtual_path(p)) {
                // by the bytes, as D3DX does; the extension only where the bytes say nothing
                using F = texture_detail::TexFormat;
                switch (texture_detail::sniff_texture_format(p)) {
                case F::dds: return load_texture_dds(device, cmd_list, srv_cpu, srv_gpu, p);
                case F::bmp:
                case F::png:
                case F::jpg: return load_texture_wic(device, cmd_list, srv_cpu, srv_gpu, p);
                case F::tga:
                    if (!texture_detail::iequals_ext(p, L".dds")) return load_texture_tga(device, cmd_list, srv_cpu, srv_gpu, p);
                    break;
                default: break;
                }
            }
            if (texture_detail::iequals_ext(p, L".dds")) return load_texture_dds(device, cmd_list, srv_cpu, srv_gpu, p);
            if (texture_detail::iequals_ext(p, L".tga")) return load_texture_tga(device, cmd_list, srv_cpu, srv_gpu, p);
            return load_texture_wic(device, cmd_list, srv_cpu, srv_gpu, p);
        } catch (...) {
            return {};
        }
    };

    const auto t0 = std::chrono::steady_clock::now();
    if (!texture_detail::iequals_ext(path, L".dds")) {
        const auto dds = path.parent_path() / (path.stem().wstring() + L".dds");
        out = take_ready(dds);
        if (!out.valid) out = take_ready(path);
        if (!out.valid) out = load_one(dds);
    } else {
        out = take_ready(path);
    }
    if (!out.valid) out = load_one(path);
    // (which textures cost a slow frame or a lot of video memory)
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (out.valid && out.resource) {
        const auto rd = out.resource->GetDesc();
        const double mb = static_cast<double>(rd.Width) * rd.Height * (rd.Format == DXGI_FORMAT_R8G8B8A8_UNORM ? 4.0 : 1.0) * 1.33 / 1048576.0;
        if (ms > 6.0 || mb > 5.0) {
            try {
                omsi::log::info("TEXBIG ms=" + std::to_string(ms) + " mb=" + std::to_string(mb) + " " + std::to_string(rd.Width) + "x" +
                                std::to_string(rd.Height) + " fmt=" + std::to_string(static_cast<int>(rd.Format)) + " " +
                                path.filename().string());
            } catch (...) {
            }
        }
    }
    return out;
}

std::filesystem::path night_picture_of(const std::filesystem::path& path) { return texture_detail::night_texture_of(path); }

bool texture_in_work(const std::filesystem::path& path, const bool start) {
    return texture_detail::texture_state(path, start, false) == texture_detail::TexState::coming;
}

void prefetch_texture_cpu_full_res(const std::filesystem::path& path) {
    try {
        const auto img = load_image_cpu_rgba(path);
        if (!img || img->rgba.empty() || img->width == 0 || img->height == 0) return;
        set_thread_ignore_texture_max_edge(true);
        auto chain = texture_detail::build_rgba_mip_chain(img->rgba.data(), img->width, img->height, img->width * 4u, 1u);
        set_thread_ignore_texture_max_edge(false);
        texture_detail::cpu_mip_cache_put(path, std::move(chain));
    } catch (...) {
        set_thread_ignore_texture_max_edge(false);
    }
}

void prefetch_textures_cpu(const std::vector<std::filesystem::path>& paths_in, const bool exact) {
    // OMSI's night textures (the same file in a `night` folder beside it, looked for by upload_mesh_gpu for every
    // texture without a [matl_nightmap]) are read here too: the main thread read them off the disk itself while
    // creating the streamed objects (stream.upload_scenery stalls of 50-400 ms on an HDD at 100 km/h)
    std::vector<std::filesystem::path> paths = paths_in;
    for (const auto& tp : paths_in) {
        if (auto night = texture_detail::night_texture_of(tp); !night.empty()) paths.push_back(std::move(night));
    }
    std::vector<std::filesystem::path> work;
    std::vector<std::filesystem::path> raw_work;
    work.reserve(paths.size());
    // The disk probes (does <stem>.dds exist, does it need CPU mips = header read) used to run for every path while
    // holding g_cpu_tex_mu. The UI thread takes that same mutex for every texture it uploads, so one big prefetch
    // stalled object creation for 100-400 ms. Probe first without the lock, then filter against the caches.
    struct Cand {
        std::filesystem::path load_p;
        std::string key;
        bool raw_only = false;
    };
    std::vector<Cand> cands;
    cands.reserve(paths.size());
    {
        std::unordered_set<std::string> seen;
        for (const auto& p : paths) {
            if (p.empty()) continue;
            if (!exact && !(t_read_on_card && &p == &paths.front())) { // (up on the card already: nobody would come for it)
                const std::string k = cpu_tex_key(p);
                std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
                if (g_on_card.count(k) > 0) continue;
            }
            const TextureOf of(p);
            Cand c;
            c.load_p = p;
            if (!texture_detail::iequals_ext(p, L".dds")) {
                const auto dds = p.parent_path() / (p.stem().wstring() + L".dds");
                if (texture_detail::listed_exists(dds)) {
                    c.raw_only = texture_max_edge() == 0 && !texture_detail::dds_file_needs_cpu_mips(dds);
                    c.load_p = dds;
                }
            } else {
                c.raw_only = texture_max_edge() == 0 && !texture_detail::dds_file_needs_cpu_mips(p);
            }
            // (sniffed here for every file: load_texture_file sniffs before it looks in the caches, and on the
            //  main thread that opened the file - a seek on an HDD - for textures already read)
            const auto fmt = is_virtual_path(c.load_p) ? texture_detail::TexFormat::unknown
                                                       : texture_detail::sniff_texture_format(c.load_p);
            if (c.raw_only && !is_virtual_path(c.load_p) && fmt != texture_detail::TexFormat::dds)
                c.raw_only = false;
            c.key = cpu_tex_key(c.load_p);
            if (!seen.insert(c.key).second) continue;
            cands.push_back(std::move(c));
        }
    }
    {
        std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
        for (auto& c : cands) {
            if (c.raw_only) {
                // (marked as being read, as the others: unmarked, the main thread read the same file beside the worker)
                if (g_raw_tex.find(c.key) == g_raw_tex.end() && g_mip_tex.find(c.key) == g_mip_tex.end() && g_reading.insert(c.key).second)
                    raw_work.push_back(std::move(c.load_p));
                continue;
            }
            if (g_mip_tex.find(c.key) != g_mip_tex.end()) continue;
            if (!g_reading.insert(c.key).second) continue; // (another worker is at it)
            work.push_back(std::move(c.load_p));
        }
    }
    struct ReadDone {
        const std::filesystem::path& p;
        ~ReadDone() {
            std::lock_guard<std::mutex> lock(g_cpu_tex_mu);
            g_reading.erase(cpu_tex_key(p));
        }
    };
    omsi::for_each_quiet(raw_work.begin(), raw_work.end(), [](const std::filesystem::path& p) {
        const ReadDone done{p};
        const TextureOf of(p);
        try {
            std::vector<std::uint8_t> bytes;
            if (!texture_detail::read_file_bytes(p, bytes)) return;
            if (texture_detail::RgbaMipChain ready; texture_detail::stage_dds(bytes, ready)) texture_detail::cpu_mip_cache_put(p, std::move(ready));
            else texture_detail::raw_file_cache_put(p, std::move(bytes));
        } catch (...) {
        }
    });
    if (work.empty()) return;

    omsi::for_each_quiet(work.begin(), work.end(), [exact](const std::filesystem::path& p) {
        const ReadDone done{p};
        const TextureOf of(p);
        try {
            (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            std::optional<CpuRgbaImage> img;
            img = load_image_cpu_rgba(p);
            if (img && !img->rgba.empty() && img->width > 0 && img->height > 0) {
                // Mip chain (scale/dilate/box filter) is pure CPU: build it here on the worker.
                auto chain = texture_detail::build_rgba_mip_chain(img->rgba.data(), img->width, img->height, img->width * 4u, 0);
                if (!exact) texture_detail::compress_mip_chain(chain);
                texture_detail::stage_mip_chain(chain);
                texture_detail::cpu_mip_cache_put(p, std::move(chain));
            }
        } catch (...) {
        }
    });
}

} // namespace omsi::gfx::dx12

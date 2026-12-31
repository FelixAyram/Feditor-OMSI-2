#include "omsi/vehicle_pack.hpp"

#include "omsi/http_client.hpp"
#include "omsi/logger.hpp"
#include "omsi/options.hpp"
#include "omsi/updater.hpp"

#include "../../third_party/miniz/miniz.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>

namespace omsi::vehicle_pack {
namespace fs = std::filesystem;
namespace {

std::atomic<int> g_state{-1}; // -1: not looked at yet
std::atomic<float> g_progress{0.f};

bool whole(const fs::path& d) {
    std::error_code ec;
    return fs::is_regular_file(d / "catalogo.txt", ec);
}

} // namespace

fs::path folder() { return options::editor_ui_prefs_path().parent_path() / "packs" / "vehicles"; }

Status status() {
    if (g_state < 0) {
        int none = -1;
        g_state.compare_exchange_strong(none, static_cast<int>(whole(folder()) ? State::Ready : State::None));
    }
    return {static_cast<State>(g_state.load()), g_progress.load()};
}

// Into a folder beside it first: a pack cut short never stands in the place of a whole one.
bool unpack(const fs::path& pack) {
    std::error_code ec;
    const fs::path to = folder(), fresh = fs::path(to).concat(L".new");
    fs::remove_all(fresh, ec);
    FILE* h = nullptr;
    if (_wfopen_s(&h, pack.c_str(), L"rb") || !h) return false;
    mz_zip_archive z{};
    bool ok = mz_zip_reader_init_cfile(&z, h, 0, 0) != 0;
    if (ok) {
        for (mz_uint i = 0; ok && i < mz_zip_reader_get_num_files(&z); ++i) {
            mz_zip_archive_file_stat st{};
            ok = mz_zip_reader_file_stat(&z, i, &st) != 0 && st.m_uncomp_size < (256ull << 20);
            if (!ok) break;
            const fs::path name = fs::u8path(st.m_filename).lexically_normal();
            // (nothing outside its folder, whatever the names in it say)
            if (name.empty() || name.is_absolute() || name.has_root_name() || name.has_root_directory() || *name.begin() == "..") {
                ok = false;
                break;
            }
            if (mz_zip_reader_is_file_a_directory(&z, i)) continue;
            std::size_t size = 0;
            void* m = mz_zip_reader_extract_to_heap(&z, i, &size, 0);
            if (!m) {
                ok = st.m_uncomp_size == 0;
                continue;
            }
            fs::create_directories((fresh / name).parent_path(), ec);
            std::ofstream f(fresh / name, std::ios::binary | std::ios::trunc);
            f.write(static_cast<const char*>(m), static_cast<std::streamsize>(size));
            f.close();
            ok = !f.fail();
            mz_free(m);
        }
        mz_zip_reader_end(&z);
    }
    std::fclose(h);
    if (ok && whole(fresh)) {
        fs::remove_all(to, ec);
        ec.clear();
        fs::rename(fresh, to, ec);
        ok = !ec;
    } else {
        ok = false;
    }
    fs::remove_all(fresh, ec);
    g_state = static_cast<int>(whole(to) ? State::Ready : State::Failed);
    log::info(std::string("vehicle pack: ") + (ok ? "in place" : "could not be unpacked"));
    return ok;
}

void download() {
    if (status().state == State::Downloading) return;
    g_progress = 0.f;
    g_state = static_cast<int>(State::Downloading);
    std::thread([] {
        std::error_code ec;
        const fs::path file = fs::temp_directory_path(ec) / kFile;
        const char* const test = std::getenv("FEDITOR_TEST_PACK"); // (another address, to try it before it is out there)
        const std::string url = test ? std::string(test) : std::string("https://github.com/") + updater::kRepo + "/releases/download/" + kRelease + "/" + kFile;
        const auto r = http::http_get_file(std::wstring(url.begin(), url.end()), file, [](std::uint64_t got, std::uint64_t all) {
            if (all > 0) g_progress = static_cast<float>(static_cast<double>(got) / static_cast<double>(all));
            return true;
        });
        if (r.status == 200 && r.error.empty()) {
            unpack(file);
        } else {
            log::warn("vehicle pack: no download, status " + std::to_string(r.status));
            g_state = static_cast<int>(whole(folder()) ? State::Ready : State::Failed);
        }
        fs::remove(file, ec);
    }).detach();
}

bool remove() {
    std::error_code ec;
    fs::remove_all(folder(), ec);
    g_state = static_cast<int>(whole(folder()) ? State::Ready : State::None);
    return !ec;
}

} // namespace omsi::vehicle_pack

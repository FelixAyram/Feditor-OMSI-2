// What one thread reads while another writes it again (1.50). Included by route_map_gen_test.cpp's self_test.
#include <atomic>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "omsi/sco_types.hpp"

static void checks_caidas(const std::function<void(const char*, bool)>& check) {
    using namespace omsi;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "feditor_caidas";
    std::error_code ec;
    fs::create_directories(dir, ec);
    const auto sco_file = dir / "a.sco";
    const auto put = [&](const char* name, int paths) {
        std::ofstream f(sco_file, std::ios::binary);
        f << "[friendlyname]\r\n" << name << "\r\n\r\n";
        for (int i = 0; i < paths; ++i) f << "[path]\r\n" << i << "\r\n0\r\n0\r\n0\r\n0\r\n10\r\n0\r\n0\r\n0\r\n0\r\n3\r\n0\r\n0\r\n";
    };
    put("the first one, longer than what fits in the string itself", 40);
    const auto* was = sco::load_sco(sco_file);
    const auto paths = was ? was->paths.size() : 0;
    const auto name = was ? was->friendly_name : std::string();
    put("another", 1);
    sco::invalidate_sco_cache(sco_file);
    const auto* now = sco::load_sco(sco_file);
    check("crash: an object's file written again is read again", was && now && now != was && now->paths.size() == 1);
    sco::invalidate_sco_cache();
    std::vector<std::string> noise; // (what was freed would be written over here)
    for (int i = 0; i < 4000; ++i) noise.push_back(std::string(static_cast<std::size_t>(16 + i % 700), 'x'));
    check("crash: who was still reading the old one goes on reading it", was && paths == 40 && was->paths.size() == paths && was->friendly_name == name);
    // one thread rewrites while others read, as when a map just generated is opened
    std::atomic<bool> stop{false};
    std::atomic<int> wrong{0};
    std::vector<std::thread> readers;
    for (int k = 0; k < 3; ++k)
        readers.emplace_back([&] {
            while (!stop)
                if (const auto* o = sco::load_sco(sco_file))
                    for (int i = 0; i < 20; ++i) wrong += o->friendly_name != "another" || o->paths.size() != 1;
        });
    for (int i = 0; i < 300; ++i) sco::invalidate_sco_cache(i % 2 ? sco_file : fs::path{});
    stop = true;
    for (auto& r : readers) r.join();
    check("crash: an object read by three while a fourth throws it out", wrong == 0);
    fs::remove_all(dir, ec);
}

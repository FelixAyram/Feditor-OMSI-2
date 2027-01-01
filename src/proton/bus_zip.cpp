// A converted bus as a .zip to hand on, laid out as its game wants it, with a read-me in the language Feditor is in.
#include "proton/bus_zip.hpp"

#include "omsi/path_utf8.hpp"
#include "ui/i18n.hpp"

#include "../../third_party/miniz/miniz.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

namespace omsi::proton::busfiles {

using ui::i18n::tr_lit;

std::string readme_name() { // (Lang's order)
    static const char* const n[ui::i18n::kLangCount] = {"Léeme.txt", "Readme.txt", "Liesmich.txt", "Lisez-moi.txt", "Leia-me.txt", "Прочти.txt", "请先阅读.txt", "Leggimi.txt", "Czytaj.txt",
                                                        "Прочитай.txt", "Čti mě.txt", "Beni oku.txt", "Olvass el.txt", "읽어보세요.txt", "お読みください.txt", "Lees mij.txt", "Citește-mă.txt", "Lies mech.txt"};
    const int i = static_cast<int>(ui::i18n::language());
    return n[i >= 0 && i < ui::i18n::kLangCount ? i : 1];
}

std::string readme_text(const std::string& name, bool to_omsi, const std::string& by, const std::string& keys) {
    std::string o = name + "\n\n";
    o += tr_lit("Creado con Feditor, el editor gratis y de código abierto para OMSI 2.");
    o += std::string("\n") + tr_lit(to_omsi ? "Este bus se convirtió de Proton Bus a OMSI 2." : "Este bus se convirtió de OMSI 2 a Proton Bus.") + "\n\n";
    o += "GitHub: https://github.com/FelixAyram/Feditor-OMSI-2\n";
    o += "OMSI WebDisk: https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/\n\n";
    o += std::string(tr_lit("Cómo instalarlo")) + "\n";
    o += std::string(tr_lit(to_omsi ? "Copiá las carpetas de este .zip adentro de la carpeta de OMSI 2." : "Copiá la carpeta «buses» de este .zip adentro de la carpeta de mods de Proton Bus.")) + "\n\n";
    if (!keys.empty()) o += std::string(tr_lit("Teclas (con el nombre que les da OMSI)")) + "\n" + keys + "\n";
    o += std::string(tr_lit("El bus sigue siendo de su autor: para publicarlo hace falta su permiso.")) + "\n";
    if (!by.empty()) o += by + "\n";
    return o;
}

bool write_utf8(const fs::path& p, const std::string& s) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << "\xEF\xBB\xBF";
    for (const char c : s) {
        if (c == '\n') f << '\r';
        f << c;
    }
    return static_cast<bool>(f);
}

fs::path zip_bus(const fs::path& dir, const std::string& name, const std::vector<std::pair<fs::path, std::string>>& what, const std::string& readme, Progress& pr) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    fs::path to = dir / fs::u8path(name + ".zip");
    for (int i = 2; fs::exists(to, ec); ++i) to = dir / fs::u8path(name + " (" + std::to_string(i) + ").zip"); // (never over another)
    std::vector<std::pair<fs::path, std::string>> files;
    std::uintmax_t size = 0;
    for (const auto& [from, as] : what) {
        if (fs::is_regular_file(from, ec)) files.push_back({from, as});
        else
            for (fs::recursive_directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec))
                if (std::error_code e2; it->is_regular_file(e2)) {
                    auto in = path_utf8(it->path().lexically_relative(from));
                    std::replace(in.begin(), in.end(), '\\', '/');
                    files.push_back({it->path(), as + "/" + in});
                }
    }
    for (const auto& [f, as] : files)
        if (const auto n = fs::file_size(f, ec); !ec) size += n;
    if (const auto sp = fs::space(dir, ec); ec || sp.available < size + (20u << 20)) return {};
    FILE* out = _wfopen(to.c_str(), L"wb");
    if (!out) return {};
    mz_zip_archive z{};
    bool good = mz_zip_writer_init_cfile(&z, out, 0) != 0;
    const bool open = good;
    std::string text = "\xEF\xBB\xBF";
    for (const char c : readme) text += c == '\n' ? std::string("\r\n") : std::string(1, c);
    good = good && mz_zip_writer_add_mem(&z, readme_name().c_str(), text.data(), text.size(), 6) != 0;
    std::size_t done = 0;
    std::vector<char> b;
    for (const auto& [f, as] : files) {
        if (!good || pr.cancel) break;
        std::ifstream in(f, std::ios::binary);
        b.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        good = in.good() || in.eof();
        good = good && mz_zip_writer_add_mem(&z, as.c_str(), b.data(), b.size(), 6) != 0;
        pr.frac = 0.93f + 0.06f * static_cast<float>(++done) / static_cast<float>(files.size());
    }
    good = good && !pr.cancel && mz_zip_writer_finalize_archive(&z) != 0;
    if (open) mz_zip_writer_end(&z);
    good = std::fclose(out) == 0 && good;
    if (!good) fs::remove(to, ec), to.clear();
    return to;
}

} // namespace omsi::proton::busfiles

namespace omsi::proton {
std::filesystem::path default_bus_zip_dir() {
    PWSTR p = nullptr;
    std::filesystem::path d;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &p))) d = p;
    CoTaskMemFree(p);
    return d.empty() ? d : d / "Feditor" / "Buses";
}
} // namespace omsi::proton

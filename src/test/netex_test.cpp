// The NeTEx reader: a small file, the same one gzipped, and that one cut short.
#include "routegen/netex_import.hpp"
#include <cstdio>
#include <filesystem>
int main(int n, char** a) {
    int bad = 0;
    for (int i = 1; i + 1 < n; i += 2) {
        const bool want = a[i][0] == '1';
        const auto r = omsi::routegen::convert_netex_file(a[i + 1], std::filesystem::path(a[i + 1]).string() + ".gtfs.zip");
        const bool ok = r.error.empty() && r.routes > 0 && r.stops > 1 && r.trips > 0;
        std::printf("%s %s: %d lines %d stops %d trips | %s | %s\n", ok == want ? "ok" : "FAIL", a[i + 1], r.routes, r.stops, r.trips, r.error.c_str(), r.notes.c_str());
        bad += ok != want;
    }
    return bad;
}

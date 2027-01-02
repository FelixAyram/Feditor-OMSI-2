#pragma once
// NeTEx (Italian profile, level 1) reader, from Feditor Renew by Technicolor789 (GNU AGPL-3.0).
// Reads a PublicationDelivery .xml or .xml.gz (e.g. CCISS NAP Lombardia
// Dataset 5486), streaming: operators, lines, stops, journey patterns,
// service journeys with passing times and the service calendar. Converts
// what it understood into an internal GTFS .zip so the existing line finder
// can search/import it. No browser, no invented data: missing coordinates,
// calendars or shapes stay missing and are reported in `notes`.
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace omsi::routegen {

struct NetexPreview {
    std::filesystem::path gtfs_zip; // converted internal GTFS (empty on error)
    std::string agency;             // operator names found (first ones)
    std::string period;             // service period, dd/mm/yyyy - dd/mm/yyyy
    std::string error;              // in the editor's language, empty on success
    std::string notes;              // honest limits (no shapes, default calendar...)
    std::vector<std::string> sample_routes;
    int operators = 0, routes = 0, stops = 0, trips = 0;
    std::uint64_t xml_bytes = 0; // decompressed XML read
};

// Blocking (worker thread). input: .xml, .xml.gz or .gz NeTEx file already on
// disk; converted GTFS is written atomically to gtfs_out.
[[nodiscard]] NetexPreview convert_netex_file(const std::filesystem::path& input,
                                              const std::filesystem::path& gtfs_out);

} // namespace omsi::routegen

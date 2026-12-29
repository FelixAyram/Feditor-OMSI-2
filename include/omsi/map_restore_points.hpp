#pragma once

// Restore points for a live OMSI map (maps/<Name>), kept outside the maps folder so OMSI never lists them:
//   <OMSI>/.feditor/restore/<Name>/
//     objects/<hash>.bin   one real copy per distinct file version (only the files Feditor wrote)
//     baseline.txt         each tracked file as it was before Feditor first wrote it ("-" = did not exist)
//     points/<id>.txt      one manifest per point: header + "rel<TAB>hash|-" for every tracked file
//
// Only files Feditor changes are tracked, so a point costs the bytes of the tiles a save changed, not a
// copy of the map. Automatic points (one per save) keep the last kMaxAutoPoints; key points ("puntos
// clave", named by the user) are never pruned. Restoring first saves an automatic "Antes de restaurar"
// point, so going back is itself undoable. The baseline is always kept: the map as it was before Feditor.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace omsi::map {

inline constexpr std::size_t kMaxAutoPoints = 10;
inline constexpr const char* kBaselinePointId = "original";

struct RestorePoint {
    std::string id;         // file stem under points/ ("original" = the baseline)
    std::int64_t time = 0;  // unix seconds
    std::string label;      // UTF-8
    bool key = false;       // user key point (never pruned)
    std::size_t files = 0;  // tracked files in the manifest
};

// <OMSI>/.feditor (hidden). live_map_dir is <OMSI>/maps/<Name>.
[[nodiscard]] std::filesystem::path feditor_data_dir(const std::filesystem::path& omsi_root);
[[nodiscard]] std::filesystem::path restore_store_dir(const std::filesystem::path& live_map_dir);

// Call before a file of the live map is replaced or deleted: records its current bytes as the baseline the
// first time the file is seen. rel is relative to live_map_dir.
bool restore_track_before_write(const std::filesystem::path& live_map_dir, const std::filesystem::path& rel);

// The bytes `rel` had before Feditor first wrote it (a file of the store, under another name); "" when it was never written
// or did not exist.
[[nodiscard]] std::filesystem::path restore_baseline_file(const std::filesystem::path& live_map_dir, const std::filesystem::path& rel);
// Says that `rel` was as `file` is (a map just generated that got the user's changes put in).
bool restore_put_baseline(const std::filesystem::path& live_map_dir, const std::filesystem::path& rel, const std::filesystem::path& file);

// New point from the current state of every tracked file. Returns its id (empty on failure).
std::string restore_create_point(const std::filesystem::path& live_map_dir, const std::string& label, bool key);

// Newest first, then the baseline entry (id kBaselinePointId) when anything is tracked.
[[nodiscard]] std::vector<RestorePoint> restore_list_points(const std::filesystem::path& live_map_dir);

// Make the live map's tracked files match point `id` (or the baseline). Saves an automatic
// "Antes de restaurar" point first. changed_out: files written or removed.
bool restore_apply_point(const std::filesystem::path& live_map_dir, const std::string& id,
                         std::size_t* changed_out = nullptr, std::string* error_out = nullptr);

bool restore_delete_point(const std::filesystem::path& live_map_dir, const std::string& id);

// Bytes used by the object store of this map.
[[nodiscard]] std::uint64_t restore_store_bytes(const std::filesystem::path& live_map_dir);

} // namespace omsi::map

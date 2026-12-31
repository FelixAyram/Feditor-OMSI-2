#pragma once
// What a place has of its own beyond the data of the whole world: on which side one drives there, and Hong Kong's own
// measurements (its bare ground every 5 m, its buildings with their heights), which its Lands Department publishes at the
// Common Spatial Data Infrastructure portal (CSDI, portal.csdi.gov.hk). No account, no key; what is read stays on disk.
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "routegen/footprints.hpp"

namespace omsi::routegen {

[[nodiscard]] bool in_hong_kong(double lat, double lon);
// The country's code, small letters. The maps of the world have Hong Kong and Macau under China's ("cn"): theirs is
// given back, for they drive on the left.
[[nodiscard]] std::string place_code(double lat, double lon, const std::string& cc);
[[nodiscard]] bool left_side(const std::string& code);
// side: Options::side. 0 as the country does, 1 on the right, 2 on the left.
[[nodiscard]] inline bool left_side(const std::string& code, int side) { return side == 2 || (side != 1 && left_side(code)); }

// Hong Kong's ground without its houses and trees, a height every 5 m. Fetched whole the first time (24 MB).
class HongKongGround {
public:
    HongKongGround();
    ~HongKongGround();
    HongKongGround(const HongKongGround&) = delete;
    HongKongGround& operator=(const HongKongGround&) = delete;
    [[nodiscard]] bool load(const std::filesystem::path& cache, const std::function<bool()>& stop, std::string& err); // blocking
    [[nodiscard]] double at(double lat, double lon) const; // (NaN: outside of it)

private:
    [[nodiscard]] const std::int16_t* block(int i) const;
    std::string file_;
    int wide_ = 0, high_ = 0, across_ = 0;
    std::vector<std::uint32_t> from_;
    mutable std::unique_ptr<std::atomic<const std::int16_t*>[]> made_;
    mutable std::mutex mu_;
};

// Its buildings inside the boxes, from the ground they stand on to the top of each. False: none could be had.
[[nodiscard]] bool hong_kong_buildings(const std::vector<Box>& boxes, const std::filesystem::path& cache, const std::function<bool()>& stop,
                                       std::vector<Footprint>& out, std::string& err);

} // namespace omsi::routegen

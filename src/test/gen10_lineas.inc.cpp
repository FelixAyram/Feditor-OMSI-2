// A line found though its file never says the town, and whole though its company registers it by sections (1.50).
// Included by route_map_gen_test.cpp's self_test. The file it reads is made up here: no network.
#include <chrono>
#include <filesystem>
#include <functional>
#include <thread>

#include "../../third_party/miniz/miniz.h"
#include "routegen/line_index.hpp"

static void checks_lineas(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "feditor_lineas_test";
    std::error_code ec;
    fs::create_directories(dir, ec);
    const fs::path zip = dir / "tramos.zip";

    // X93 in three sections, M - G, G - W and W - S, none of which says a town; a rare way of the last one; another X93 elsewhere
    std::string trips = "route_id,service_id,trip_id,trip_headsign,direction_id,shape_id\n", times = "trip_id,arrival_time,departure_time,stop_id,stop_sequence\n";
    const auto run = [&](const std::string& route, const std::string& id, const std::string& head, int there, const std::vector<std::string>& stops, int n) {
        for (int k = 0; k < n; ++k) {
            const std::string t = id + "_" + std::to_string(k);
            trips += route + ",1," + t + "," + head + "," + std::to_string(there) + ",\n";
            int q = 0;
            for (const auto& s : stops) times += t + ",08:0" + std::to_string(q) + ":00,08:0" + std::to_string(q) + ":00," + s + "," + std::to_string(q + 1) + "\n", ++q;
        }
    };
    run("mg", "a", "Market Place", 0, {"m9", "x1", "g1"}, 4), run("mg", "b", "Bus Station", 1, {"g2", "x1", "m11"}, 4);
    run("gw", "c", "Bus Station", 0, {"g1", "x2", "w"}, 4), run("gw", "d", "Market Place", 1, {"w", "x2", "g2"}, 4);
    run("ws", "e", "Railway Station Stop S", 0, {"w", "x3", "s"}, 4), run("ws", "f", "Bus Station", 1, {"s", "x3", "w"}, 4);
    run("ws", "g", "University", 0, {"w", "x3", "u"}, 1);
    run("far", "h", "Market Place", 0, {"f1", "f2"}, 4);
    run("c24", "i", "Centre", 0, {"c1", "c2"}, 4);
    const std::pair<const char*, std::string> tables[] = {
        {"agency.txt", "agency_id,agency_name,agency_url,agency_timezone\n1,North Line,http://a,Europe/London\n2,Other Buses,http://b,Europe/London\n3,Coastliner Buses,http://c,Europe/London\n"},
        {"routes.txt", "route_id,agency_id,route_short_name,route_long_name,route_type\nmg,1,X93,Bus Station Stand 11 - Market Place,3\ngw,1,X93,Bus Station - Market Place,3\n"
                       "ws,1,X93,Bus Station - Railway Station Stop S,3\nfar,2,X93,Osborne Street - Market Place,3\nc24,3,24,Bus Station - Centre,3\n"},
        {"stops.txt", "stop_id,stop_name,stop_lat,stop_lon\nm9,Bus Station Stand 9,54.5762,-1.2398\nm11,Bus Station Stand 11,54.5760,-1.2393\nx1,Mill Lane,54.55,-1.15\n"
                      "g1,Market Place,54.5355,-1.0529\ng2,Market Place,54.5354,-1.0523\nx2,Moor Road,54.51,-0.80\nw,Bus Station,54.4848,-0.6160\nx3,Cliff Top,54.38,-0.50\n"
                      "s,Railway Station Stop S,54.2800,-0.4056\nu,University,54.2623,-0.3918\nf1,Osborne Street,51.88,0.90\nf2,Market Place,52.05,1.15\n"
                      "c1,Bus Station,53.87,-3.04\nc2,Centre,53.81,-3.05\n"},
        {"trips.txt", trips}, {"stop_times.txt", times},
    };
    mz_zip_archive z{};
    bool made = mz_zip_writer_init_file(&z, zip.string().c_str(), 0);
    for (const auto& [name, text] : tables) made = made && mz_zip_writer_add_mem(&z, name, text.data(), text.size(), 6);
    made = made && mz_zip_writer_finalize_archive(&z);
    mz_zip_writer_end(&z);
    check("lines: the file to look in is made", made);

    LineFinder f;
    f.start(dir);
    f.own(zip);
    const auto ask = [&](const char* words) {
        f.ask(words, "");
        std::shared_ptr<const LineFinder::View> v;
        for (int i = 0; i < 300; ++i, std::this_thread::sleep_for(std::chrono::milliseconds(20)))
            if (v = f.view(); v && v->text == words && !v->reading && v->lines > 0) break;
        return v;
    };
    const auto plain = ask("X93"), town = ask("X93 Scarborough"), firm = ask("X93 North"), other = ask("X94 Scarborough"), now = ask("24 Transpora");
    check("lines: by its number, all of them", plain && plain->hits.size() == 4 && !plain->loose);
    check("lines: with a town its file never says, all of that number, and it is told", town && town->hits.size() == 4 && town->loose);
    check("lines: with words that fit, those alone", firm && firm->hits.size() == 3 && !firm->loose);
    check("lines: a number nobody has is still nobody's", other && other->hits.empty() && !other->loose);
    check("lines: a company by the name on its buses", now && now->hits.size() == 1 && !now->loose);

    const auto whole = [&](const char* name) { // the ways a map takes of that row
        std::vector<std::string> v;
        if (!plain) return v;
        for (const auto& h : plain->hits) {
            if (h.line.name != name) continue;
            const auto w = ways_of(h, "", dir, std::make_shared<Sweep>());
            for (const auto i : there_and_back(w)) v.push_back(w[i].gtfs_shape.substr(0, 1));
        }
        std::sort(v.begin(), v.end());
        return v;
    };
    const std::vector<std::string> all{"a", "b", "c", "d", "e", "f"};
    check("lines: one in three sections is whole from its middle one", whole("Bus Station - Market Place") == all);
    check("lines: and from one of its ends, the other way round", whole("Bus Station Stand 11 - Market Place") == all && whole("Bus Station - Railway Station Stop S") == all);
    check("lines: one of another company that ends at a place of the same name stays alone", whole("Osborne Street - Market Place") == std::vector<std::string>{"h"});

    // two sections under one name, and a bus that only goes half way: that one is not a section
    const auto way = [](const char* id, double x0, double x1) {
        LineVariant v;
        v.ref = "7", v.gtfs_shape = id, v.lat = v.end_lat = 50, v.lon = x0, v.end_lon = x1;
        return v;
    };
    std::vector<LineVariant> w{way("a", 1, 1.3), way("b", 1.3, 1), way("half", 1.3, 1.1), way("half back", 1.1, 1.3), way("c", 1.3, 1.5), way("d", 1.5, 1.3)};
    join_ways(w, {});
    std::string took;
    for (const auto i : there_and_back(w)) took += w[i].gtfs_shape + " ";
    check("lines: sections of one name are told from a bus that turns back half way", took == "a b c d " && w.size() == 6);

    check("lines: a stop that is in every town", no_town_said("Bus Station") && no_town_said("Market Place") && no_town_said("Railway Station Stop S") && no_town_said("Bus Station Stand 11"));
    check("lines: one that says where it is", !no_town_said("Scarborough, Rail Station") && !no_town_said("Osborne Street") && !no_town_said("Acomb Shops") && !no_town_said(""));
}

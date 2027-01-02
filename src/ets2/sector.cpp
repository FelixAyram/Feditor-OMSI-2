// The layout follows scs-parser-rs (Yugveer06) and maps (truckermudgeon), both GPL-3.0, and ts-map (dariowouters, MIT); what
// .data holds was worked out from TruckLib's description of it and checked with maps the game's editor saved.
#include "ets2/sector.hpp"

#include <algorithm>
#include <cstdio>
#undef near // (windows.h)
#undef far
#undef small

namespace omsi::ets2 {
namespace {

Node read_node(Reader& r) {
    Node n;
    n.uid = r.get<u64>();
    n.pos.x = r.get<i32>() / 256.0;
    n.pos.y = r.get<i32>() / 256.0;
    n.pos.z = r.get<i32>() / 256.0;
    n.rot.w = r.get<float>();
    n.rot.x = r.get<float>();
    n.rot.y = r.get<float>();
    n.rot.z = r.get<float>();
    n.back = r.get<u64>();
    n.fwd = r.get<u64>();
    n.flags = r.get<u32>();
    return n;
}

void skip_plants(Reader& r, int n) { r.skip(static_cast<u64>(n) * 16); } // token, u16, u8, u8, u16, u16
void skip_spheres(Reader& r) { r.skip(static_cast<u64>(r.count(20)) * 20); }

// A ground material has a turn of its own since some version between 877 and 884, and the corners can be moved since one near 860:
// where the file does not make sense with them, it is read again without.
thread_local bool g_turn = true, g_moved = true;

Grid read_grid(Reader& r) {
    Grid g;
    for (u16 n = r.get<u16>(); n > 0; --n) {
        const u64 m = r.get<u64>();
        g.materials.emplace_back(m, g_turn ? r.get<u16>() : u16(0));
    }
    for (u16 n = r.get<u16>(); n > 0; --n) g.colors.push_back(r.get<u32>());
    g.rows = r.get<u16>();
    g.cols = r.get<u16>();
    g.quads.resize(r.count(4));
    for (u32& q : g.quads) q = r.get<u32>();
    if (!g_moved) return g;
    for (auto* l : {&g.offsets, &g.normals}) {
        l->resize(r.count(16));
        for (auto& o : *l) {
            o.x = r.get<u16>();
            o.y = r.get<u16>();
            o.d = r.f3();
        }
    }
    return g;
}

std::vector<u64> u64s(Reader& r) {
    std::vector<u64> v(r.count(8));
    for (u64& x : v) x = r.get<u64>();
    return v;
}
void skip_list(Reader& r, std::size_t each) { r.skip(static_cast<u64>(r.count(each)) * each); }

void read_body(Item& it, Reader& r, u32 v);

Item read_item(Reader& r, u32 v) {
    Item it;
    it.type = r.get<u32>();
    it.uid = r.get<u64>();
    for (float& f : it.lo) f = r.get<float>();
    for (float& f : it.hi) f = r.get<float>();
    it.flags = r.get<u32>();
    it.dist = r.get<u8>();
    read_body(it, r, v);
    return it;
}

// Items inside items (compounds) come out here, to be put beside the others.
thread_local std::vector<Item>* g_inner = nullptr;
thread_local std::vector<Node>* g_inner_nodes = nullptr;

void read_sign(Item& it, Reader& r, u32 v) {
    it.name = r.get<u64>();
    it.nodes = {r.get<u64>()};
    if (v < 875) {
        r.skip(72);
    } else {
        it.look = r.get<u64>();
        it.variant = r.get<u64>();
        r.skip(static_cast<u64>(r.get<u8>()) * 24);
    }
    if (r.text().empty()) return;
    if (v >= 906)
        for (u32 n = r.count(9); n > 0; --n) {
            r.skip(8);
            const u8 f = r.get<u8>();
            if (f & 1) r.skip(2);
            if (f & 2) r.skip(8);
        }
    for (u32 n = r.count(16); n > 0; --n) {
        r.skip(12);
        for (u32 k = r.count(6); k > 0; --k) {
            const u16 t = r.get<u16>();
            r.skip(4);
            if (t == 1) r.skip(1);
            else if (t == 2 || t == 3 || t == 4) r.skip(4);
            else if (t == 6) r.skip(8);
            else if (t == 5) {
                auto s = r.text();
                if (!s.empty()) it.texts.push_back(std::move(s));
            }
        }
    }
}

void read_trigger(Item& it, Reader& r) {
    skip_list(r, 8);
    it.nodes = u64s(r);
    for (u32 n = r.count(12); n > 0; --n) {
        r.skip(8);
        const i32 over = r.get<i32>();
        if (over < 0) continue;
        r.skip(static_cast<u64>(over) * 4);
        for (u32 k = r.count(8); k > 0; --k) (void)r.text();
        skip_list(r, 8);
        r.skip(8);
    }
    if (it.nodes.size() == 1) r.skip(4);
}

void read_body(Item& it, Reader& r, u32 v) {
    const auto two = [&] {
        const u64 a = r.get<u64>();
        it.nodes = {a, r.get<u64>()};
    };
    const auto one = [&] { it.nodes = {r.get<u64>()}; };
    switch (it.type) {
    case kTerrain:
        two();
        r.skip(24);
        it.length = r.get<float>();
        if (v > 901) r.skip(4);
        it.seed = r.get<u32>();
        r.skip(30);
        for (Side& s : it.side) {
            s.size = r.get<u16>() / 10.0;
            s.profile = r.get<u64>();
            s.coef = r.get<float>();
            r.skip(12);
            skip_plants(r, 3);
            r.skip(4);
        }
        skip_spheres(r);
        for (Side& s : it.side) s.grid = read_grid(r);
        for (Side& s : it.side) {
            s.edge_r = r.get<u64>();
            s.edge_look_r = r.get<u64>();
        }
        if (v < 884) r.skip(8);
        break;
    case kBuildings:
        it.name = r.get<u64>();
        it.look = r.get<u64>();
        two();
        it.length = r.get<float>();
        r.skip(8);
        skip_list(r, 4);
        break;
    case kRoad:
        it.road_flags = r.get<u32>();
        it.name = r.get<u64>();
        if (v > 893) r.skip(16);
        for (Side& s : it.side) s.variant = r.get<u64>();
        for (Side& s : it.side) {
            s.edge_r = r.get<u64>();
            s.edge_l = r.get<u64>();
        }
        for (Side& s : it.side) {
            s.profile = r.get<u64>();
            s.coef = r.get<float>();
        }
        for (Side& s : it.side) s.look = r.get<u64>();
        it.material = r.get<u64>();
        r.skip(60);
        for (Side& s : it.side) s.height = r.get<i32>() / 100.0;
        two();
        it.length = r.get<float>();
        break;
    case kPrefab:
        it.name = r.get<u64>();
        it.variant = r.get<u64>();
        it.parts = u64s(r);
        it.nodes = u64s(r);
        it.linked = u64s(r);
        r.skip(8);
        it.origin = r.get<u16>();
        r.skip(it.nodes.size() * 12);
        it.semaphores = r.get<u64>();
        break;
    case kModel:
        it.name = r.get<u64>();
        it.look = r.get<u64>();
        it.variant = r.get<u64>();
        it.parts = u64s(r);
        one();
        it.scale = r.f3();
        r.skip(v > 884 ? 16 : 12);
        break;
    case kCompany:
        r.skip(24);
        one();
        {
            const u32 n = r.count(8);
            r.skip(static_cast<u64>(n) * 8);
            if (v < 900) for (int i = 0; i < 5; ++i) skip_list(r, 8);
            else r.skip(static_cast<u64>(n) * 4);
        }
        break;
    case kService:
    case kFuelPump:
        one();
        r.skip(8);
        skip_list(r, 8);
        break;
    case kCutPlane: it.nodes = u64s(r); break;
    case kMover:
        skip_list(r, 8);
        it.name = r.get<u64>();
        r.skip(v >= 895 ? 32 : 24);
        skip_list(r, 4);
        it.nodes = u64s(r);
        break;
    case kNoWeather:
        r.skip(v > 900 ? 28 : v >= 895 ? 12 : 8);
        one();
        break;
    case kCity:
        it.name = r.get<u64>();
        r.skip(8);
        one();
        break;
    case kHinge:
        it.name = r.get<u64>();
        it.look = r.get<u64>();
        one();
        r.skip(8);
        break;
    case kAnimated:
        skip_list(r, 8);
        it.name = r.get<u64>();
        one();
        break;
    case kOverlay:
        it.name = r.get<u64>();
        one();
        break;
    case kFerry:
        it.name = r.get<u64>();
        r.skip(8);
        one();
        r.skip(12);
        break;
    case kSound:
        it.name = r.get<u64>();
        r.skip(v < 884 ? 12 : 16);
        one();
        break;
    case kGarage:
        it.name = r.get<u64>();
        r.skip(4);
        one();
        r.skip(8);
        skip_list(r, 8);
        break;
    case kCameraPoint:
        skip_list(r, 8);
        one();
        break;
    case kWalker:
        r.skip(28);
        skip_list(r, 4);
        it.nodes = u64s(r);
        break;
    case kTrigger: read_trigger(it, r); break;
    case kSign: read_sign(it, r, v); break;
    case kBusStop:
        it.name = r.get<u64>();
        r.skip(8);
        one();
        break;
    case kTrafficArea:
        skip_list(r, 8);
        it.nodes = u64s(r);
        r.skip(12);
        break;
    case kBezier:
        it.control.resize(16);
        for (V3& p : it.control) p = r.f3();
        it.tess_x = r.get<u16>();
        it.tess_z = r.get<u16>();
        if (v < 884) r.skip(4);
        one();
        r.skip(37);
        skip_spheres(r);
        it.side[0].grid = read_grid(r);
        break;
    case kCompound: {
        one();
        for (u32 n = r.count(57); n > 0; --n) {
            Item in = read_item(r, v);
            if (g_inner) g_inner->push_back(std::move(in));
        }
        for (u32 n = r.count(56); n > 0; --n) {
            const Node nd = read_node(r);
            if (g_inner_nodes) g_inner_nodes->push_back(nd);
        }
        break;
    }
    case kTrajectory:
        it.nodes = u64s(r);
        r.skip(v >= 895 ? 8 : 12);
        skip_list(r, 28);
        skip_list(r, 16);
        if (v >= 895) skip_list(r, 8);
        else r.skip(4);
        break;
    case kMapArea:
        it.nodes = u64s(r);
        r.skip(4);
        break;
    case kFarModel:
        r.skip(8);
        skip_list(r, 20);
        if (v >= 895) skip_list(r, 8);
        it.nodes = u64s(r);
        break;
    case kCurve: {
        const auto curve = [&](bool sub) {
            Item::Curve c;
            if (sub) {
                c.model = r.get<u64>();
                r.skip(8);
            } else {
                r.skip(4);
            }
            c.stretch = r.get<float>();
            c.scale = r.get<float>();
            c.step = r.get<float>();
            r.skip(v > 884 ? 40 : 28);
            c.look = r.get<u64>();
            if (v <= 884) r.skip(8);
            skip_list(r, 4);
            if (sub) r.skip(20);
            return c;
        };
        if (v < 907) {
            const u64 model = r.get<u64>();
            two();
            if (v > 884) r.skip(16);
            it.length = r.get<float>();
            it.curves.push_back(curve(false));
            it.curves[0].model = model;
        } else {
            two();
            r.skip(16);
            it.length = r.get<float>();
            for (u32 m = r.get<u32>(); m; m &= m - 1) it.curves.push_back(curve(true));
        }
        break;
    }
    case kCameraPath:
        for (int i = v > 884 ? 0 : 1; i < 4; ++i) skip_list(r, 8);
        skip_list(r, 40);
        r.skip(4);
        break;
    case kCutscene:
        skip_list(r, 8);
        one();
        for (u32 n = r.count(20); n > 0; --n) {
            skip_list(r, 4);
            for (u32 k = r.count(8); k > 0; --k) (void)r.text();
            skip_list(r, 8);
            r.skip(8);
        }
        break;
    case kHookup:
        (void)r.text();
        one();
        break;
    case kVisibility:
        one();
        r.skip(8);
        skip_list(r, 8);
        break;
    case kGate:
        it.name = r.get<u64>();
        it.nodes = u64s(r);
        for (int i = 0; i < 2; ++i) {
            (void)r.text();
            r.skip(4);
        }
        break;
    default: throw std::runtime_error("item type " + std::to_string(it.type));
    }
}

u32 check_header(Reader& r) {
    const u32 v = r.get<u32>();
    r.skip(12);
    if (v < 825 || v > 999) throw std::runtime_error("version " + std::to_string(v));
    return v;
}

void put_node(Writer& w, const Node& n) {
    w.put(n.uid);
    w.put(static_cast<i32>(std::lround(n.pos.x * 256)));
    w.put(static_cast<i32>(std::lround(n.pos.y * 256)));
    w.put(static_cast<i32>(std::lround(n.pos.z * 256)));
    w.f(n.rot.w);
    w.f(n.rot.x);
    w.f(n.rot.y);
    w.f(n.rot.z);
    w.put(n.back);
    w.put(n.fwd);
    w.put(n.flags);
}
void put_header(Writer& w) {
    w.put(kVersion);
    w.put(token("euro2"));
    w.put(u32(3));
}
void put_grid(Writer& w, const Grid& g) {
    w.put(static_cast<u16>(g.materials.size()));
    for (const auto& [m, rot] : g.materials) {
        w.put(m);
        w.put(rot);
    }
    w.put(static_cast<u16>(g.colors.size()));
    for (const u32 c : g.colors) w.put(c);
    w.put(g.rows);
    w.put(g.cols);
    w.put(static_cast<u32>(g.quads.size()));
    for (const u32 q : g.quads) w.put(q);
    for (const auto* l : {&g.offsets, &g.normals}) {
        w.put(static_cast<u32>(l->size()));
        for (const auto& o : *l) {
            w.put(o.x);
            w.put(o.y);
            w.f3(o.d);
        }
    }
}
void put_u64s(Writer& w, const std::vector<u64>& v) {
    w.put(static_cast<u32>(v.size()));
    for (const u64 x : v) w.put(x);
}

void put_item(Writer& w, const Item& it) {
    w.put(it.type);
    w.put(it.uid);
    for (const float f : it.lo) w.put(f);
    for (const float f : it.hi) w.put(f);
    w.put(it.flags);
    w.put(it.dist);
    const auto node = [&](std::size_t i) { w.put(i < it.nodes.size() ? it.nodes[i] : u64(0)); };
    switch (it.type) {
    case kTerrain:
        node(0);
        node(1);
        w.zeros(24);
        w.f(it.length);
        w.f(0);
        w.put(it.seed);
        w.zeros(30);
        for (const Side& s : it.side) {
            w.put(static_cast<u16>(std::lround(s.size * 10)));
            w.put(s.profile);
            w.f(s.coef);
            w.put(u64(0));
            w.f(1);
            w.zeros(48);
            w.zeros(4);
        }
        w.put(u32(0));
        for (const Side& s : it.side) put_grid(w, s.grid);
        for (const Side& s : it.side) {
            w.put(s.edge_r);
            w.put(s.edge_look_r);
        }
        break;
    case kRoad:
        w.put(it.road_flags);
        w.put(it.name);
        w.zeros(16);
        for (const Side& s : it.side) w.put(s.variant);
        for (const Side& s : it.side) {
            w.put(s.edge_r);
            w.put(s.edge_l);
        }
        for (const Side& s : it.side) {
            w.put(s.profile);
            w.f(s.coef);
        }
        for (const Side& s : it.side) w.put(s.look);
        w.put(it.material);
        w.zeros(60);
        for (const Side& s : it.side) w.put(static_cast<i32>(std::lround(s.height * 100)));
        node(0);
        node(1);
        w.f(it.length);
        break;
    case kPrefab:
        w.put(it.name);
        w.put(it.variant);
        put_u64s(w, it.parts);
        put_u64s(w, it.nodes);
        put_u64s(w, it.linked);
        w.put(u64(0));
        w.put(it.origin);
        for (std::size_t i = 0; i < it.nodes.size(); ++i) {
            w.put(token("profile0"));
            w.f(1);
        }
        w.put(it.semaphores);
        break;
    case kModel:
        w.put(it.name);
        w.put(it.look);
        w.put(it.variant);
        put_u64s(w, it.parts);
        node(0);
        w.f3(it.scale);
        w.put(u64(0));
        w.put(u32(0xffffffff));
        w.f(0);
        break;
    default: throw std::logic_error("item type not written");
    }
}

} // namespace

std::string sector_name(int x, int z) {
    char b[32];
    std::snprintf(b, sizeof b, "sec%+05d%+05d", x, z);
    return b;
}
bool sector_of_name(const std::string& file, int& x, int& z) {
    return file.size() > 13 && file[13] == '.' && std::sscanf(file.c_str(), "sec%5d%5d", &x, &z) == 2;
}

MapHeader read_mbd(const std::string& bytes) {
    Reader r(bytes);
    MapHeader h;
    h.version = check_header(r);
    // (the older ones have no number of their own: told by what is left)
    if (r.left() >= 8 + 12 + 4 + 16 + 4 + 9) h.id = r.get<u64>();
    h.start = r.f3();
    r.skip(4);
    h.start_rot.w = r.get<float>();
    h.start_rot.x = r.get<float>();
    h.start_rot.y = r.get<float>();
    h.start_rot.z = r.get<float>();
    r.skip(4);
    h.scale = r.get<float>();
    if (r.left() >= 4) h.city_scale = r.get<float>();
    return h;
}
std::string write_mbd(const MapHeader& h) {
    Writer w;
    put_header(w);
    w.put(h.id);
    w.f3(h.start);
    w.put(u32(0x4b000800));
    w.f(h.start_rot.w);
    w.f(h.start_rot.x);
    w.f(h.start_rot.y);
    w.f(h.start_rot.z);
    w.put(u32(0xb2c0c0de));
    w.f(h.scale);
    w.f(h.city_scale);
    w.put(u8(0));
    return w.out;
}

static void read_items_once(Sector& s, const std::string& bytes, const std::string& what) {
    Reader r(bytes);
    std::vector<Node> inner_nodes;
    try {
        s.version = check_header(r);
    } catch (const std::exception& e) {
        s.problems.push_back(what + ": " + e.what());
        return;
    }
    const auto nodes_from = [&](std::size_t at) {
        r.seek(at);
        for (u32 n = r.count(56); n > 0; --n) {
            const Node nd = read_node(r);
            s.nodes[nd.uid] = nd;
        }
    };
    std::vector<Item> inner;
    try {
        const u32 n = r.get<u32>();
        g_inner = &inner;
        g_inner_nodes = &inner_nodes;
        for (u32 i = 0; i < n; ++i) {
            Item it = read_item(r, s.version);
            s.items.push_back(std::move(it));
        }
        nodes_from(r.at());
    } catch (const std::exception& e) {
        s.problems.push_back(what + ": " + e.what());
        // the nodes: where their number, they and the list after them fill the file to its end
        const std::size_t end = bytes.size();
        for (std::size_t at = std::min(r.at(), end); at + 64 <= end; ++at) {
            u32 n = 0, m = 0;
            std::memcpy(&n, bytes.data() + at, 4);
            if (!n || static_cast<u64>(n) * 56 + 8 > end - at) continue;
            const std::size_t k = at + 4 + static_cast<std::size_t>(n) * 56;
            std::memcpy(&m, bytes.data() + k, 4);
            if (static_cast<u64>(m) * 8 != end - k - 4) continue;
            nodes_from(at);
            break;
        }
    }
    g_inner = nullptr;
    g_inner_nodes = nullptr;
    for (auto& it : inner) s.items.push_back(std::move(it));
    for (const auto& nd : inner_nodes) s.nodes[nd.uid] = nd;
}

void read_items(Sector& s, const std::string& bytes, const std::string& what) {
    u32 v = 0;
    if (bytes.size() >= 4) std::memcpy(&v, bytes.data(), 4);
    g_turn = g_moved = true;
    if (v < 884) { // (see g_turn)
        std::size_t best = ~std::size_t(0);
        bool turn = v >= 880, moved = v >= 860;
        for (int k = 0; k < 3 && best; ++k) { // both, only the corners, none
            g_turn = k == 0;
            g_moved = k < 2;
            Sector t;
            read_items_once(t, bytes, what);
            if (t.problems.size() < best) best = t.problems.size(), turn = g_turn, moved = g_moved;
        }
        if (best) turn = v >= 880, moved = v >= 860;
        g_turn = turn;
        g_moved = moved;
    }
    read_items_once(s, bytes, what);
    g_turn = g_moved = true;
}

void read_data(Sector& s, const std::string& bytes) {
    g_turn = s.version >= 880;
    g_moved = s.version >= 860;
    std::unordered_map<u64, Item*> by;
    for (Item& it : s.items)
        if (it.type == kRoad || it.type == kPrefab) by[it.uid] = &it;
    Reader r(bytes);
    int lost = 0;
    try {
        check_header(r);
        for (;;) {
            const std::size_t at = r.at();
            if (r.left() < 8) break;
            const u64 uid = r.get<u64>();
            if (uid == ~u64(0)) break;
            const auto it = by.find(uid);
            bool ok = it != by.end() && it->second->type == kRoad;
            if (ok) {
                Item t;
                const std::size_t from = r.at();
                const auto sides = [&] {
                    t = *it->second;
                    r.seek(from + 8);
                    for (Side& d : t.side) {
                        r.skip(24);
                        d.size = r.get<u16>() / 10.0;
                        skip_plants(r, 3);
                        r.skip(8);
                        d.grid = read_grid(r);
                    }
                };
                try {
                    for (int k = 0;; ++k) try { // (see g_turn)
                            sides();
                            break;
                        } catch (const std::exception&) {
                            if (k == 3) throw;
                            g_turn = k == 0;
                            g_moved = k < 2;
                        }
                    t.has_data = true;
                    *it->second = std::move(t);
                } catch (const std::exception&) {
                    ok = false;
                    ++lost;
                }
            }
            // on to the next known number: what is between (the middle strip, more plants, all of a crossing's) is not used and
            // changes from one version of the game to the next
            std::size_t k = ok ? r.at() : at + 8;
            for (; k + 8 <= bytes.size(); ++k) {
                u64 u;
                std::memcpy(&u, bytes.data() + k, 8);
                if (u != uid && by.count(u)) break;
            }
            if (k + 8 > bytes.size()) break;
            r.seek(k);
        }
    } catch (const std::exception& e) {
        s.problems.push_back(std::string(".data: ") + e.what());
    }
    if (lost) s.problems.push_back(".data: " + std::to_string(lost) + " lost");
}

std::string write_items(const std::vector<const Item*>& items, const std::unordered_map<u64, Node>& nodes) {
    Writer w;
    put_header(w);
    auto order = items;
    std::sort(order.begin(), order.end(), [](const Item* a, const Item* b) { return a->uid < b->uid; });
    w.put(static_cast<u32>(order.size()));
    std::vector<u64> used;
    for (const Item* it : order) {
        put_item(w, *it);
        used.insert(used.end(), it->nodes.begin(), it->nodes.end());
    }
    std::sort(used.begin(), used.end());
    used.erase(std::unique(used.begin(), used.end()), used.end());
    w.put(static_cast<u32>(used.size()));
    for (const u64 u : used) put_node(w, nodes.at(u));
    w.put(u32(0));
    return w.out;
}

std::string write_data(const std::vector<const Item*>& items) {
    Writer w;
    put_header(w);
    auto order = items;
    std::sort(order.begin(), order.end(), [](const Item* a, const Item* b) { return a->uid < b->uid; });
    for (const Item* it : order) {
        if (it->type == kRoad) {
            w.put(it->uid);
            w.put(u64(0)); // overlay
            for (const Side& s : it->side) {
                w.zeros(24);
                w.put(static_cast<u16>(std::lround(s.size * 10)));
                w.zeros(48);
                w.put(u64(0));
                put_grid(w, s.grid);
            }
            w.put(u64(0)); // the strip between two carriageways
            w.put(u32(0xffffffff));
            w.put(u16(0));
            w.put(it->seed);
            w.f(0);
            w.zeros(12);
            for (const u16 v : {50, 50, 1000, 1000}) w.put(v);
            w.put(u32(0));
            for (int i = 0; i < 6; ++i) w.put(u32(0));
            for (const Side& s : it->side) {
                w.put(s.edge_look_r);
                w.put(s.edge_look_l);
            }
        } else if (it->type == kPrefab) {
            constexpr int kCorners = 6;
            w.put(it->uid);
            w.put(it->look);
            for (int i = 0; i < kCorners; ++i) {
                w.zeros(6);
                w.zeros(32);
            }
            w.put(u32(0));
            w.put(it->seed);
            w.put(u32(0));
            w.zeros(kCorners * 24);
            Grid g;
            g.materials = {{token("0"), 0}};
            g.colors = {0x00ffffff};
            for (int i = 0; i < kCorners; ++i) put_grid(w, g);
        }
    }
    w.put(~u64(0));
    return w.out;
}

std::string write_desc() {
    Writer w;
    w.put(u32(3));
    w.put(i32(0));
    w.put(i32(0));
    w.put(static_cast<i32>(kSectorM * 256));
    w.put(static_cast<i32>(kSectorM * 256));
    w.put(u32(0));
    w.put(token("default"));
    w.put(token("default"));
    return w.out;
}

Way::Way(const Node& a, const Node& b, double len) : p0(a.pos), p1(b.pos), t0(a.rot.rotate({0, 0, -len})), t1(b.rot.rotate({0, 0, -len})) {}
V3 Way::at(double t) const {
    const double a = t * t, b = a * t;
    return p0 * (2 * b - 3 * a + 1) + t0 * (b - 2 * a + t) + p1 * (3 * a - 2 * b) + t1 * (b - a);
}
V3 Way::dir(double t) const {
    const double a = t * t;
    return p0 * (6 * a - 6 * t) + t0 * (3 * a - 4 * t + 1) + p1 * (6 * t - 6 * a) + t1 * (3 * a - 2 * t);
}
double way_length(const V3& p0, const V3& d0, const V3& p1, const V3& d1) {
    double len = length(p1 - p0);
    for (int i = 0; i < 12; ++i) {
        Node a, b;
        a.pos = p0;
        b.pos = p1;
        Way w(a, b, len);
        w.t0 = unit(d0) * len;
        w.t1 = unit(d1) * len;
        double s = 0;
        V3 last = p0;
        for (int k = 1; k <= 64; ++k) {
            const V3 q = w.at(k / 64.0);
            s += length(q - last);
            last = q;
        }
        if (std::abs(s - len) < 1e-4) return s;
        len = s;
    }
    return len;
}

double row_width(std::size_t i) {
    static constexpr int k[] = {1, 1, 1, 2, 6, 6, 10, 10, 10, 20, 40, 50, 50, 50, 100};
    return k[std::min<std::size_t>(i, std::size(k) - 1)];
}
int rows_for(double size) {
    int n = 0;
    for (double left = size; left > 1e-6; ++n) left -= row_width(static_cast<std::size_t>(n));
    return n;
}

} // namespace omsi::ets2

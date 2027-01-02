// The phone's street tools with the fingers, and the crossings: feditor_cross_test <work> <demo folder> <assets> [out.png]
#include "app/app.hpp"
#include "gen/cross.hpp"
#include "gen/gen.hpp"
#include "omsi/crossing_height_deform.hpp"
#include "omsi/junction_gen.hpp"

#include "tests/egl.hpp"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb/stb_image_write.h"
#include <algorithm>
#include <cstdio>
#include <unistd.h>

using namespace feditor;
namespace {
int g_checks = 0, g_failed = 0;
void check(bool ok, const char* what, int line) {
    ++g_checks;
    if (!ok) ++g_failed, std::printf("FAILED line %d  %s\n", line, what);
}
#define CHECK(x) check((x), #x, __LINE__)
void ready(Engine& e) {
    int quiet = 0;
    for (int i = 0; i < 6000 && quiet < 5; ++i) e.frame(0.02f, 0), quiet = e.ready() ? quiet + 1 : 0, usleep(1000);
}
void shot(const std::string& file, int w, int h) {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(w * h * 4));
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    for (std::size_t i = 3; i < px.size(); i += 4) px[i] = 255;
    stbi_flip_vertically_on_write(1);
    stbi_write_png(file.c_str(), w, h, 4, px.data(), w * 4);
}
} // namespace
int main(int argc, char** argv) {
    if (argc < 4) return 2;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const int w = 960, h = 720;
    if (!egl(w, h)) return std::puts("no EGL"), 1;
    const fs::path work = argv[1];
    fs::remove_all(work);
    fs::create_directories(work);
    fs::copy(argv[2], work / "omsi", fs::copy_options::recursive);
    gen::set_home(argv[3]);
    vfs::set_cache_dir((work / "cache").string());
    auto b = vfs::begin(vfs::posix_provider(), fs::absolute(work / "omsi").string());
    vfs::scan_posix(*b);
    (void)vfs::publish(b);
    Engine en(work / "textures", 3);
    en.profile(1);
    std::string error;
    CHECK(en.gl_start(error) && en.open("/feditor/omsi", "/feditor/omsi/maps/Feditor_Demo/global.cfg", error));
    en.size(w, h);
    Editor ed(en);
    use_crossings(ed);
    en.fingers = &ed;
    const float X = 450, Y = 450;
    en.orbit = {{X, Y, 0}, 0, 80, 190};
    ready(en);
    auto& sc = en.scene();
    const TileKey mid{1, 1};
    const auto at = [&](float x, float y, float z) {
        float sx = 0, sy = 0;
        CHECK(en.renderer().project(en.camera, {x, y, z}, sx, sy));
        return std::pair{sx, sy};
    };
    double t = 1;
    const auto tap = [&](float x, float y) {
        const auto [a, q] = at(x, y, sc.ground_z(x, y));
        en.touch({Touch::down, 1, a, q, t}), en.touch({Touch::up, 1, a, q, t + .05}), t += 1;
    };
    const auto draw = [&](float x0, float y0, float x1, float y1) {
        const auto [a, q] = at(x0, y0, sc.ground_z(x0, y0));
        const auto [c, d] = at(x1, y1, sc.ground_z(x1, y1));
        en.touch({Touch::down, 1, a, q, t});
        for (int i = 1; i <= 12; ++i) en.touch({Touch::move, 1, a + (c - a) * static_cast<float>(i) / 12.f, q + (d - q) * static_cast<float>(i) / 12.f, t + i * .02}), en.frame(0.02f, 0);
        en.touch({Touch::up, 1, c, d, t + .4}), t += 1;
    };
    const auto find = [&](std::int32_t id) {
        const auto d = sc.data(mid);
        const auto i = std::find_if(d->splines.begin(), d->splines.end(), [&](const auto& s) { return s.id == id; });
        return i == d->splines.end() ? om::SplineInst{} : *i;
    };
    const auto end_of = [&](const om::SplineInst& s) { return omsi::spline::evaluate_spline(s, s.length); };

    // streets drawn with a finger: one to the free end of another, from both sides
    ed.place_file = "Splines/Feditor_Demo/calle.sli";
    ed.tool = Tool::street;
    draw(405, 400, 430, 400);
    const auto first = ed.selected().id;
    draw(498, 430, 498, 480);
    const auto second = ed.selected().id;
    CHECK(first && second && second != first);
    const std::size_t had = sc.data(mid)->splines.size();
    draw(432, 401, 497, 428); // from the end of the first to the start of the second
    const auto joined = find(ed.selected().id);
    const auto a = find(first), z = find(second);
    std::printf("  joined with %zu streets\n", sc.data(mid)->splines.size() - had);
    CHECK(joined.prev_id == first && a.next_id == joined.id);
    CHECK(z.prev_id != 0);
    const auto last = find(z.prev_id);
    const auto e = end_of(last);
    CHECK(std::hypot(e.x - z.position.x, e.y - z.position.y) < 0.05f && std::fabs(std::remainder(e.heading_rad * 57.29578f - z.heading_deg, 360.f)) < 1.f);
    CHECK(std::fabs(e.z - z.position.z) < 0.05f);
    const auto ea = end_of(a);
    CHECK(std::hypot(ea.x - joined.position.x, ea.y - joined.position.y) < 0.05f && std::fabs(std::remainder(ea.heading_rad * 57.29578f - joined.heading_deg, 360.f)) < 1.f);
    CHECK(ed.undo() && sc.data(mid)->splines.size() == had);
    // the same by itself
    ed.select({Kind::spline, first, mid, {}, 0});
    CHECK(ed.fill());
    CHECK(find(first).next_id != 0 && find(second).prev_id != 0);
    CHECK(ed.undo());
    // AA: one end, then the other
    ed.tool = Tool::join;
    tap(430, 400);
    CHECK(ed.join.from);
    tap(498, 430);
    std::printf("  AA: made %d '%s'\n", ed.join.n, ed.join.why.c_str());
    CHECK(ed.join.n == 1 && !ed.join.from && find(first).next_id != 0 && find(second).prev_id != 0);
    CHECK(ed.undo() && find(first).next_id == 0);
    tap(430, 400), tap(440, 440); // (on nothing: it is left)
    CHECK(!ed.join.from);
    ed.tool = Tool::street;
    while (ed.can_undo()) ed.undo();
    ready(en);

    // two streets over each other: a crossing where a finger says
    draw(450, 400, 450, 500), ready(en);
    draw(400, 452, 500, 452), ready(en);
    const auto n_streets = sc.data(mid)->splines.size(), n_objects = sc.data(mid)->objects.size();
    ed.tool = Tool::cross;
    ed.crossing.options = "kind=0;corner=6;zebra=1;lights=0";
    tap(453, 449);
    std::printf("  crossing: ok %d '%s' streets %d links %d walks %d  %s\n", ed.crossing.ok, ed.crossing.why.c_str(), ed.crossing.arms, ed.crossing.lanes, ed.crossing.walks, ed.crossing.options.c_str());
    CHECK(ed.crossing.ok && ed.crossing.arms == 4 && ed.crossing.lanes >= 12);
    CHECK(sc.data(mid)->splines.size() == n_streets + 2 && sc.data(mid)->objects.size() == n_objects + 1);
    const auto made = sc.data(mid)->objects.back();
    ready(en);
    if (argc > 4) shot(std::string(argv[4]) + "1.png", w, h);
    // every mouth of it meets an end of a street
    {
        const auto* s = omsi::sco::load_sco(made.sco_path);
        CHECK(s && !s->paths.empty());
        int cars = 0, met = 0;
        for (const auto& r : sc.data(mid)->splines) {
            const auto def = omsi::spline::load_sli_shared(r.sli_path);
            for (const auto& lane : def->paths)
                for (const float k : {0.f, static_cast<float>(r.length)}) {
                    const auto j = omsi::spline::evaluate_spline(r, k, lane.lateral, lane.height);
                    if (lane.typ != 0 || std::hypot(j.x - made.position.x, j.y - made.position.y) > 30) continue;
                    ++cars;
                    for (const auto& p : s->paths) {
                        const auto q = omsi::sco::sco_path_to_spline_inst(p);
                        bool ok = false;
                        for (const float l : {0.f, static_cast<float>(q.length)}) {
                            const auto m = omsi::spline::evaluate_spline(q, l);
                            ok = ok || (p.type == 0 && std::hypot(made.position.x + m.x - j.x, made.position.y + m.y - j.y) < 0.3f);
                        }
                        if (ok) {
                            ++met;
                            break;
                        }
                    }
                }
        }
        std::printf("  lanes at its edge %d, met by a street %d\n", cars, met);
        CHECK(cars == 8 && met == 8); // (four streets, two lanes each)
    }
    // another option: made again in its place, still one step to undo
    const auto steps = [&] { int n = 0; while (ed.undo()) ++n; for (int i = 0; i < n; ++i) ed.redo(); return n; };
    ed.cross_options("kind=1;ring=14;lanes=1;zebra=1;lights=0");
    std::printf("  roundabout: ok %d '%s' streets %d links %d\n", ed.crossing.ok, ed.crossing.why.c_str(), ed.crossing.arms, ed.crossing.lanes);
    CHECK(ed.crossing.ok && ed.crossing.arms == 4);
    CHECK(sc.data(mid)->objects.size() == n_objects + 1 && steps() == 3);
    ready(en);
    if (argc > 4) shot(std::string(argv[4]) + "2.png", w, h);
    // one made before is taken up again with a tap on it, and its lights go with it
    const auto ring = sc.data(mid)->objects.back();
    ed.crossing = {};
    ed.cross_at({450, 450, 0}, {Kind::object, ring.id, mid, {}, 0});
    CHECK(ed.crossing.ok && ed.crossing.options.find("kind=1") != std::string::npos);
    ed.cross_options("kind=0;corner=7;zebra=1;lights=1");
    std::printf("  again: ok %d '%s' streets %d posts %d objects %zu\n", ed.crossing.ok, ed.crossing.why.c_str(), ed.crossing.arms, ed.crossing.posts, sc.data(mid)->objects.size() - n_objects);
    CHECK(ed.crossing.ok && ed.crossing.arms == 4);
    {
        const auto d = sc.data(mid);
        CHECK(std::none_of(d->objects.begin(), d->objects.end(), [&](const auto& o) { return o.id == ring.id; }));
    }
    ready(en);
    if (argc > 4) shot(std::string(argv[4]) + "3.png", w, h);
    // nothing to join: it says so and changes nothing
    const auto edits = ed.edits();
    ed.cross_at({330, 560, 0}, {});
    CHECK(!ed.crossing.ok && !ed.crossing.why.empty() && ed.edits() == edits);
    // a street drawn to a mouth of the crossing goes lane on lane
    ed.tool = Tool::look;
    while (ed.can_undo()) ed.undo();
    ready(en);
    // an object put near a lane stands on it, the way it goes
    ed.place_file = "Splines/Feditor_Demo/calle.sli", ed.tool = Tool::street, draw(420, 420, 420, 480), ready(en);
    ed.tool = Tool::place, ed.place_file = "Sceneryobjects/Feditor_Demo/arbol.sco", ed.snap = true;
    {
        const auto s = find(ed.selected().id);
        const auto def = omsi::spline::load_sli_shared(s.sli_path);
        const auto p = omsi::spline::evaluate_spline(s, 30, def->paths[0].lateral + 0.8f);
        ed.clear();
        tap(300 + p.x, 300 + p.y);
        const auto& q = ed.selected();
        const auto on = omsi::spline::evaluate_spline(s, 30, def->paths[0].lateral);
        std::printf("  object %.2f from its lane, heading %.1f\n", std::fabs(q.at.x - 300 - on.x), q.yaw);
        CHECK(q.kind == Kind::object && std::fabs(q.at.x - 300 - on.x) < 0.1f);
    }
    std::string backup;
    CHECK(ed.save(error, backup));
    en.close();
    en.gl_stop();
    vfs::unmount();
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
}

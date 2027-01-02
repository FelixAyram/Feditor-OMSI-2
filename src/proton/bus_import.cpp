// A Proton Bus bus as an OMSI 2 one: its .3ds pieces as .o3d, sorted by what their names say they do, its texts as a .bus with
// a plain script of ours. Positions are the same in both (x right, y ahead, z up); in Proton's texts posY is the height and
// posZ the way ahead. Its turns are Unity's: about an axis, clockwise looking along it from its tip - as OMSI's anim_rot.
#include "omsi/proton_bus.hpp"

#include "omsi/logger.hpp"
#include "omsi/o3d_writer.hpp"
#include "proton/bus_common.hpp"
#include "proton/bus_zip.hpp"
#include "ui/i18n.hpp"

// (compiled once, in miniaudio_impl.cpp: declarations only here, with its options)
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#include "miniaudio/miniaudio.h"

#include <array>
#include <functional>
#include <map>
#include <numeric>
#include <set>
#include <tuple>

namespace omsi::proton {

namespace fs = std::filesystem;
namespace rg = omsi::routegen;
using namespace busfiles;
using ui::i18n::tr_lit;

namespace {

constexpr double kSag = 0.10; // how far the springs give under the bus: the body is written that much higher, the wheels are not

[[noreturn]] void no_write() { throw std::runtime_error(tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco.")); }

std::string fmt(const char* f, int a) {
    char b[300];
    std::snprintf(b, sizeof(b), tr_lit(f), a);
    return b;
}
std::string fmt(const char* f, int a, int c) {
    char b[300];
    std::snprintf(b, sizeof(b), tr_lit(f), a, c);
    return b;
}
bool inside(const fs::path& p) { // (a mod's own folder, never above it)
    if (p.empty() || p.is_absolute() || p.has_root_path()) return false;
    return std::none_of(p.begin(), p.end(), [](const fs::path& c) { return c == ".."; });
}
bool is_file(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}

// Any .wav, .mp3 or .flac as the plain .wav OMSI plays.
bool to_wav(const fs::path& from, const fs::path& to, int* rate) {
    std::ifstream in(from, std::ios::binary);
    const std::string raw((std::istreambuf_iterator<char>(in)), {});
    if (raw.empty()) return false;
    const auto want = ma_decoder_config_init(ma_format_s16, 0, 0);
    ma_decoder d;
    if (ma_decoder_init_memory(raw.data(), raw.size(), &want, &d) != MA_SUCCESS) return false;
    const std::uint32_t ch = d.outputChannels, hz = d.outputSampleRate;
    std::vector<std::int16_t> all, some(4096 * static_cast<std::size_t>(ch));
    while (ch && all.size() < 60u * 1000 * 1000) {
        ma_uint64 got = 0;
        const auto r = ma_decoder_read_pcm_frames(&d, some.data(), 4096, &got);
        all.insert(all.end(), some.begin(), some.begin() + static_cast<std::ptrdiff_t>(got * ch));
        if (r != MA_SUCCESS || got == 0) break;
    }
    ma_decoder_uninit(&d);
    if (all.empty() || !hz) return false;
    std::string h = "RIFF";
    const auto put4 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) h += static_cast<char>(v >> (8 * i) & 255); };
    const auto put2 = [&](std::uint32_t v) { for (int i = 0; i < 2; ++i) h += static_cast<char>(v >> (8 * i) & 255); };
    const auto bytes = static_cast<std::uint32_t>(all.size() * 2);
    put4(36 + bytes), h += "WAVEfmt ", put4(16), put2(1), put2(ch), put4(hz), put4(hz * ch * 2), put2(ch * 2), put2(16), h += "data", put4(bytes);
    std::ofstream out(to, std::ios::binary);
    out.write(h.data(), static_cast<std::streamsize>(h.size()));
    out.write(reinterpret_cast<const char*>(all.data()), static_cast<std::streamsize>(bytes));
    if (!out.flush()) no_write();
    if (rate) *rate = static_cast<int>(hz);
    return true;
}

double value(const Section& s, const char* key, double other = 0) {
    const auto it = s.find(key);
    return it == s.end() ? other : real(it->second, other);
}
const Section* section(const Ini& i, const std::string& name) {
    for (const auto& [n, k] : i.s)
        if (n == name) return &k;
    return nullptr;
}
V3 place(const Section& s) { return {value(s, "posx"), value(s, "posz"), value(s, "posy")}; }

struct Door {
    char side = 'r';
    int no = 1, part = 0;
    V3 at;
    bool in = false, out = false;
    std::map<int, std::pair<V3, double>> leaf; // its hinge and how far it turns (degrees)
    double opens = 1.5, shuts = 0.8;
    int first = 0; // its number among the script's
};
struct Axle {
    double y = 0, x = 1.05, z = 0.5, radius = 0.5;
    int part = 0;
    bool steers = false, driven = false;
};

// What a mod says, read once for the look and for the conversion.
struct Mod {
    Ini ini;
    fs::path base, pictures, skins;
    std::vector<fs::path> models;
    std::vector<Door> doors;
    std::vector<Axle> axles;
    Ini model, wheels, engine, lights, sounds;
    std::string name, tmpl, why;
    bool joined = false, manual = false; // manual: that gearbox was asked for, or is the only one
    bool has_auto = false, has_manual = false, truck = false;
    int parts = 1;
    double joint[2]{};                   // where each part hangs from the one before

    int part_of(double y) const {
        int k = 0;
        while (k + 1 < parts && y < joint[k]) ++k;
        return k;
    }
    int part_of(const Section& s, double y) const { // (articulated_part counts from one)
        const double v = value(s, "articulated_part");
        return v > 0.5 ? (std::clamp)(static_cast<int>(v + 0.01) - 1, 0, parts - 1) : part_of(y);
    }
    int part_of(const std::string& n) const { return (std::min)(parts - 1, has(n, "_t2_") ? 2 : has(n, "_t1_") ? 1 : 0); }

    std::string text(const char* s, const char* k) const { return ini.get(s, k); }
    fs::path file(const std::string& n) const {
        const auto p = named(n);
        return n.empty() || !inside(p) ? fs::path() : base / p;
    }
    bool read(const fs::path& at) {
        const auto missing = [&](const std::string& what) {
            char b[300];
            std::snprintf(b, sizeof(b), tr_lit("No se pudo leer el bus: falta %s"), what.c_str());
            why = b;
            return false;
        };
        std::error_code ec;
        ini = read_ini(at);
        name = text("mod", "name");
        if (name.empty()) name = path_utf8(at.stem());
        if (ini.s.empty()) return why = tr_lit("Este bus está protegido por su autor o en un formato cerrado, y no se abre."), false;
        const auto dir = named(text("config", "basedir"));
        if (!inside(dir)) return missing("baseDir");
        base = at.parent_path() / dir;
        if (!fs::is_directory(base, ec)) return missing(path_utf8(dir));
        const auto sub = [&](const char* k) {
            const auto n = text("folders", k);
            const auto p = named(n.empty() ? k : n);
            return inside(p) ? base / p : base;
        };
        pictures = sub("textures"), skins = sub("skins");
        tmpl = lower(text("data", "template"));
        truck = tmpl.starts_with("truck_");
        parts = tmpl.starts_with("biarticulated") ? 3 : truck || tmpl.starts_with("articulated") ? 2 : 1;
        joined = parts > 1;
        model = read_ini(file(text("config", "models1")));
        for (const auto& [n, s] : model.s)
            if (n.find("3ds") != std::string::npos)
                for (int i = 1; i <= 40; ++i)
                    if (const auto it = s.find("model" + std::to_string(i)); it != s.end() && !it->second.empty()) {
                        const auto p = file(it->second);
                        if (p.empty() || !is_file(p)) return missing(it->second);
                        std::ifstream in(p, std::ios::binary);
                        char m[2]{};
                        in.read(m, 2);
                        if (m[0] != 'M' || m[1] != 'M') return why = tr_lit("Este bus está protegido por su autor o en un formato cerrado, y no se abre."), false;
                        models.push_back(p);
                    }
        if (models.empty()) return missing("models1");
        wheels = read_ini(file(text("config", "wheels1")));
        for (int i = 1; i <= 6; ++i) {
            const auto* l = section(wheels, "leftwheel" + std::to_string(i));
            const auto* r = section(wheels, "rightwheel" + std::to_string(i));
            if (!l && !r) continue;
            const auto& w = l ? *l : *r;
            Axle a;
            a.y = value(w, "posz"), a.z = value(w, "posy", 0.5), a.radius = (std::clamp)(value(w, "radius", 0.5), 0.2, 0.9);
            a.x = (std::clamp)(std::fabs(value(w, "posx", 1.05)), 0.5, 1.6);
            axles.push_back(a);
        }
        if (axles.size() < 2) return missing("wheels1");
        std::sort(axles.begin(), axles.end(), [](const Axle& a, const Axle& b) { return a.y > b.y; });
        // trucks: the template says how many of the axles are the tractor's (truck_6x4_3: three, and three of the trailer)
        const int own = truck && tmpl.size() > 6 ? (std::clamp)((tmpl[6] - '0') / 2, 2, 3) : 0;
        for (const int k : {0, 1}) {
            const auto* j = section(ini, k ? "posjoint2" : "posjoint1");
            const double other = truck && static_cast<int>(axles.size()) > own ? axles[static_cast<std::size_t>(own - 1)].y + 0.3 : k ? joint[0] - 7 : 0;
            joint[k] = j ? value(*j, "posz", other) : other;
        }
        for (std::size_t i = 0; i < axles.size(); ++i) axles[i].part = truck ? (static_cast<int>(i) < own ? 0 : 1) : part_of(axles[i].y);
        drive();
        for (const char side : {'r', 'l'})
            for (int k = 1; k <= 6; ++k) {
                const std::string key = (side == 'r' ? "rightdoor" : "leftdoor") + std::to_string(k);
                const auto f = file(text("doors", key.c_str()));
                if (f.empty() || !is_file(f)) continue;
                const auto d = read_ini(f);
                const auto* s = section(d, key);
                if (!s)
                    for (const auto& [n, q] : d.s)
                        if (!s && q.count("anim_type")) s = &q;
                if (!s) continue;
                Door o;
                o.side = side, o.no = k, o.at = place(*s);
                o.part = part_of(*s, o.at.y);
                o.in = value(*s, "isentrance") > 0.5, o.out = value(*s, "isexit") > 0.5;
                if (!o.in && !o.out) o.out = true;
                o.opens = (std::clamp)(value(*s, "anim_time_1", 1.5), 0.3, 6.0), o.shuts = (std::clamp)(value(*s, "anim_time_2", o.opens), 0.3, 6.0);
                for (int l = 1; l <= 4; ++l)
                    if (const auto* p = section(d, "anim1_door" + std::to_string(l))) o.leaf[l] = {place(*p), value(*s, ("anim_rotate_" + std::to_string(l)).c_str(), (l % 2) == (side == 'r') ? -90 : 90)};
                o.first = static_cast<int>(doors.size());
                doors.push_back(o);
            }
        auto e = file(text("config", "engine1auto"));
        const auto m = file(text("config", "engine1manual"));
        has_auto = !e.empty() && is_file(e), has_manual = !m.empty() && is_file(m);
        manual = has_manual && (manual || !has_auto);
        engine = read_ini(manual ? m : e);
        lights = read_ini(file(text("config", "lights1")));
        sounds = read_ini(file(text("config", "sounds1")));
        return true;
    }
    void drive() { // which axles are driven and which steer, by the template's name
        std::vector<std::size_t> front, back;
        for (std::size_t i = 0; i < axles.size(); ++i) (axles[i].part ? back : front).push_back(i);
        if (front.empty()) front.push_back(0);
        axles[front[0]].steers = true;
        const std::string t = truck ? tmpl.substr(6) : tmpl;
        const auto starts = [&](const char* w) { return t.starts_with(w); };
        const bool fixed = truck || has(tmpl, "nodirectional");
        if (starts("8x") && !fixed && front.size() > 2) axles[front[1]].steers = true;
        if (starts("6x2") && !fixed) axles[front.back()].steers = true;
        if (has(tmpl, "pusher_double") && !back.empty()) axles[back.back()].steers = true;
        if (starts("4x2_forward")) axles[front[0]].driven = true;
        else if (starts("4x4"))
            for (const auto i : front) axles[i].driven = true;
        else if (starts("6x2") && front.size() > 2) axles[front[1]].driven = true;
        else if (starts("8x2") && front.size() > 3) axles[front[2]].driven = true;
        else if ((starts("6x4") || starts("8x4")) && front.size() > 2) axles[front[front.size() - 1]].driven = axles[front[front.size() - 2]].driven = true;
        else if (has(tmpl, "pusher") && !back.empty()) axles[back[0]].driven = true;
        else axles[front.back()].driven = true;
    }
    std::vector<fs::path> skin_files() const {
        std::vector<fs::path> v;
        std::error_code ec;
        for (fs::directory_iterator it(skins, ec), end; !ec && it != end; it.increment(ec))
            if (lower(path_utf8(it->path().extension())) == ".txt") v.push_back(it->path());
        std::sort(v.begin(), v.end());
        return v;
    }
};

// ---- the script ----
// One text for every bus: the numbers go in its constants, the doors are written out one by one.
const char* const kScript = R"(
{init}
	1 (S.L.bremse_feststell)
	1 (S.L.antrieb_getr_gangvorwahl)
	1 (S.L.pb_marcha)
	-1 (S.L.pb_ti)
	-1 (S.L.pb_ti_menu)
	-1 (S.L.pb_ti_ia)
	-1 (S.L.pb_ti_hora)
	22 (S.L.pb_grados)
	1 (S.L.pb_toma)
	1 (S.L.pb_uno)
	(L.S.Weather_Temperature) (S.L.Cabinair_Temp)
	1 (S.L.Refresh_Strings)
{end}

{frame}
	(L.S.Timegap) 0.0005 max 0.1 min (S.L.pb_dt)
	(L.L.Velocity_Ground) abs (S.L.pb_v)
	(M.L.pb_motor)
	(M.L.pb_frenos)
	(M.L.pb_puertas)
	(M.L.pb_luces)
	(M.L.pb_tablero)
	(M.L.pb_clima)
	(M.L.pb_destino)
{end}

{frame_ai}
'	traffic: the same, with the controls the game sets
	(L.S.Timegap) 0.0005 max 0.1 min (S.L.pb_dt)
	(L.L.Velocity_Ground) abs (S.L.pb_v)
	(L.L.AI_Engine) -0.5 > (S.L.elec_busbar_main_sw)
	(L.L.elec_busbar_main_sw) (S.L.engine_on)
	0 (S.L.bremse_feststell)
	4 (S.L.antrieb_getr_gangvorwahl)
	(L.L.AI_Light) 0.5 > 2 * (S.L.lights_sw_pos)
	(L.L.AI_Interiorlight) 0.5 > (S.L.cp_licht_unterdeck_sw)
	(L.L.AI_Blinker_R) (L.L.AI_Blinker_L) - (S.L.lights_sw_blinker)
	(M.L.pb_ia_puertas)
	(M.L.pb_motor)
	(M.L.pb_frenos)
	(M.L.pb_puertas)
	(M.L.pb_luces)
	(M.L.pb_tablero)
	(M.L.pb_clima)
	(M.L.pb_destino)
	(L.L.Brake) (C.L.pb_freno) * (S.L.Brakeforce)
{end}

{trigger:cp_batterietrennschalter_toggle}
	1 (L.L.elec_busbar_main_sw) - (S.L.elec_busbar_main_sw)
	(L.L.elec_busbar_main_sw) 0.5 <
	{if}
		1 (S.L.pb_pare)
		(T.L.ev_pb_corriente_no)
	{else}
		(T.L.ev_pb_corriente_si)
	{endif}
{end}

{trigger:kw_m_enginestart}
	1 (S.L.elec_busbar_main_sw)
	(L.L.engine_on) 0.5 <
	{if}
		1 (S.L.engine_starter)
		0 (S.L.pb_burro)
		(T.L.ev_pb_prende)
	{endif}
{end}

{trigger:kw_m_enginestart_off}
	0 (S.L.engine_starter)
{end}

{trigger:kw_m_engineshutdown}
	1 (S.L.pb_pare)
{end}

{trigger:automatic_R}
	(L.L.pb_v) 2 <
	{if}
		0 (S.L.antrieb_getr_gangvorwahl)
	{endif}
	-1 (S.L.pb_pide)
	(M.L.pb_cambia)
{end}

{trigger:automatic_N}
	1 (S.L.antrieb_getr_gangvorwahl)
	0 (S.L.pb_pide)
	(M.L.pb_cambia)
{end}

{trigger:automatic_D}
	4 (S.L.antrieb_getr_gangvorwahl)
	(L.L.pb_cambio) 1 max (S.L.pb_pide)
	(M.L.pb_cambia)
{end}

{trigger:automatic_1}
	4 (S.L.antrieb_getr_gangvorwahl)
	1 (S.L.pb_pide)
	(M.L.pb_cambia)
{end}

{trigger:automatic_2}
	4 (S.L.antrieb_getr_gangvorwahl)
	2 (S.L.pb_pide)
	(M.L.pb_cambia)
{end}

{trigger:gear_up}
	(L.L.pb_cambio) 1 + (S.L.pb_pide)
	(M.L.pb_cambia)
{end}

{trigger:gear_down}
	(L.L.pb_cambio) 1 - (S.L.pb_pide)
	(M.L.pb_cambia)
{end}

@CAMBIOS@'	another gear: the clutch goes by itself for a moment when the foot is not on it
{macro:pb_cambia}
	(C.L.pb_manual) 0.5 > (L.L.AI) 0.5 < &&
	{if}
		(L.L.pb_pide) -1 max (C.L.pb_marchas) min (S.L.pb_pide)
		(L.L.pb_pide) 0 < (L.L.pb_v) 2 > &&
		{if}
			(L.L.pb_cambio) (S.L.pb_pide)
		{endif}
		(L.L.pb_pide) (L.L.pb_cambio) = !
		{if}
			(L.L.pb_pide) (S.L.pb_cambio)
			0.45 (S.L.pb_solo)
			(T.L.ev_pb_cambio)
		{endif}
	{endif}
{end}

{macro:pb_motor}
	(L.L.elec_busbar_main_sw) (S.L.elec_busbar_main)
	(L.L.elec_busbar_main_sw) (S.L.engine_injection_on)
	(L.L.engine_starter)
	{if}
		(L.L.pb_burro) (L.L.pb_dt) + (S.L.pb_burro)
		(L.L.engine_n) 230 (L.L.engine_n) - (L.L.pb_dt) 6 * * + (S.L.engine_n)
		(L.L.pb_burro) 0.9 >
		{if}
			1 (S.L.engine_on)
			0 (S.L.engine_starter)
		{endif}
	{endif}
	(L.L.pb_pare) (L.L.engine_on) &&
	{if}
		0 (S.L.engine_on)
		(T.L.ev_pb_apaga)
	{endif}
	0 (S.L.pb_pare)
'	gear: up later with the foot down, down in time; 0 none, -1 reverse
	(L.L.pb_t) (L.L.pb_dt) + (S.L.pb_t)
	1 (S.L.pb_toma)
	(C.L.pb_manual) 0.5 > (L.L.AI) 0.5 < &&
	{if}
		(L.L.pb_cambio) (S.L.pb_marcha)
		(L.L.pb_cambio) 0 > 3 * 1 + (L.L.pb_cambio) 0 < - (S.L.antrieb_getr_gangvorwahl)
		(L.L.pb_solo) (L.L.pb_dt) - 0 max (S.L.pb_solo)
		1.15 (L.L.Clutch) 1.3 * - 0 max 1 min (L.L.pb_solo) 0.12 < * (S.L.pb_toma)
	{else}
	(L.L.antrieb_getr_gangvorwahl) 0.5 <
	{if}
		-1 (S.L.pb_marcha)
	{else}
		(L.L.antrieb_getr_gangvorwahl) 1.5 <
		{if}
			0 (S.L.pb_marcha)
		{else}
			(L.L.pb_marcha) 1 max (S.L.pb_marcha)
			(L.L.n_Wheel) (C.L.pb_puente) * (L.L.pb_marcha) (F.L.pb_rel) * (S.L.pb_nt)
			(L.L.pb_t) 1.2 >
			{if}
				(L.L.pb_nt) (C.L.pb_ralenti) 0.45 0.35 (L.L.Throttle) * + (C.L.pb_max) (C.L.pb_ralenti) - * + > (L.L.pb_marcha) (C.L.pb_marchas) < &&
				{if}
					(L.L.pb_marcha) 1 + (S.L.pb_marcha)
					0 (S.L.pb_t)
				{else}
					(L.L.pb_nt) (C.L.pb_ralenti) 1.08 * 200 (L.L.Throttle) * + < (L.L.pb_marcha) 1 > &&
					{if}
						(L.L.pb_marcha) 1 - (S.L.pb_marcha)
						0 (S.L.pb_t)
					{endif}
				{endif}
			{endif}
		{endif}
	{endif}
	{endif}
	(L.L.pb_marcha) 0 < 7 * (L.L.pb_marcha) 0 max + (S.L.pb_palanca_n)
	(L.L.pb_marcha) (F.L.pb_rel) (S.L.pb_r)
	(L.L.n_Wheel) (C.L.pb_puente) * (L.L.pb_r) * 0 max (S.L.pb_nt)
'	with a door open it does not pull
	(L.L.Throttle) 1 (L.L.pb_abiertas) - * (L.L.engine_on) * (S.L.pb_gas)
	(L.L.pb_marcha) 0 =
	{if}
		(C.L.pb_ralenti) (L.L.pb_gas) (C.L.pb_max) (C.L.pb_ralenti) - * + (S.L.pb_obj)
	{else}
		(C.L.pb_ralenti) (L.L.pb_gas) (C.L.pb_calado) (C.L.pb_ralenti) - * 1 (L.L.pb_nt) (C.L.pb_calado) / - 0 max * + (L.L.pb_nt) max (S.L.pb_obj)
'		with the clutch down it turns on its own
		(L.L.pb_obj) (L.L.pb_toma) * (C.L.pb_ralenti) (L.L.pb_gas) (C.L.pb_max) (C.L.pb_ralenti) - * + 1 (L.L.pb_toma) - * + (S.L.pb_obj)
	{endif}
	(L.L.engine_on)
	{if}
		(L.L.engine_n) (L.L.pb_obj) (L.L.engine_n) - 1 (L.L.pb_dt) 5 * min * + (S.L.engine_n)
	{else}
		(L.L.engine_starter) 0.5 <
		{if}
			0 (L.L.engine_n) (L.L.pb_dt) 700 * - max (S.L.engine_n)
		{endif}
	{endif}
'	torque: the engine's curve, more of it while the converter slips, a little to creep, and the drag with the foot off
	(L.L.engine_n) (F.L.pb_par) (L.L.pb_gas) * (L.L.engine_n) (C.L.pb_max) < * 1 (C.L.pb_conv) 1 (L.L.pb_nt) (L.L.engine_n) 100 max / 1 min - * + * (S.L.engine_M)
	(L.L.pb_nt) (C.L.pb_ralenti) < (L.L.Brake) 0.1 < && (L.L.bremse_halte) 0.5 < && (L.L.engine_on) &&
	{if}
		(L.L.engine_M) (C.L.pb_par_max) 0.11 * 1 (L.L.pb_nt) (C.L.pb_ralenti) / - * + (S.L.engine_M)
	{endif}
	(L.L.pb_gas) 0.02 < (L.L.pb_nt) (C.L.pb_ralenti) > &&
	{if}
		(L.L.engine_M) (C.L.pb_par_max) 0.08 * (L.L.pb_nt) (C.L.pb_max) / * - (S.L.engine_M)
	{endif}
	(L.L.engine_M) (L.L.pb_r) * (C.L.pb_puente) * 0.93 * (L.L.pb_toma) * (S.L.M_Wheel)
	(L.L.pb_r) 0 =
	{if}
		0 (S.L.M_Wheel)
	{endif}
	(L.L.engine_n) (C.L.pb_max) / (S.L.pb_giros)
	(L.L.pb_gas) (L.L.engine_on) * (S.L.pb_carga)
{end}

{trigger:parking_brake_toggle}
	1 (L.L.bremse_feststell) - (S.L.bremse_feststell)
	(L.L.bremse_feststell)
	{if}
		(T.L.ev_pb_mano_pone)
	{else}
		(T.L.ev_pb_mano_suelta)
	{endif}
{end}

{trigger:parking_brake_release}
	0 (S.L.bremse_feststell)
{end}

{trigger:parking_brake_set}
	1 (S.L.bremse_feststell)
{end}

{trigger:bus_20h-switch}
	1 (L.L.bremse_halte) - (L.L.pb_v) 2 < * (S.L.bremse_halte)
{end}

{macro:pb_frenos}
	(L.L.Brake) 0.05 > (L.L.pb_pedal) = !
	{if}
		(L.L.Brake) 0.05 > (S.L.pb_pedal)
		(L.L.pb_pedal)
		{if}
			(T.L.ev_pb_freno)
		{endif}
	{endif}
	(L.L.pb_abiertas) (L.L.pb_v) 1.5 < &&
	{if}
		1 (S.L.bremse_halte)
	{else}
		(L.L.Throttle) 0.04 > (L.L.pb_v) 3 > ||
		{if}
			0 (S.L.bremse_halte)
		{endif}
	{endif}
'	and the air it drives against, which the game leaves to the script
	(L.L.Brake) (C.L.pb_freno) * (L.L.bremse_feststell) (L.L.bremse_halte) 0.6 * max (C.L.pb_mano) * max (L.L.pb_v) (L.L.pb_v) * 0.24 * + (C.L.pb_ruedas) / (S.L.pb_f)
	(L.L.AI) 0.5 >
	{if}
		0 (S.L.pb_f)
	{endif}
@RUEDAS@{end}

@PUERTAS@
{trigger:horn}
	(L.L.elec_busbar_main)
	{if}
		(T.L.ev_pb_bocina)
	{endif}
{end}

{trigger:kw_scheinwerfer_toggle}
	(L.L.lights_sw_pos) 2 = 1 - abs 2 * (S.L.lights_sw_pos)
{end}

{trigger:kw_standlicht_toggle}
	(L.L.lights_sw_pos) 1 = 1 - abs (S.L.lights_sw_pos)
{end}

{trigger:kw_fernlicht_toggle}
	1 (L.L.lights_sw_fern) - (S.L.lights_sw_fern)
{end}

{trigger:blinker_left_set}
	-1 (S.L.lights_sw_blinker)
{end}

{trigger:blinker_right_set}
	1 (S.L.lights_sw_blinker)
{end}

{trigger:blinker_off}
	0 (S.L.lights_sw_blinker)
{end}

{trigger:blinker_left_toggle}
	(L.L.lights_sw_blinker) -1 = 1 - (S.L.lights_sw_blinker)
{end}

{trigger:blinker_right_toggle}
	1 (L.L.lights_sw_blinker) 1 = - (S.L.lights_sw_blinker)
{end}

{trigger:blinker_warn_toggle}
	1 (L.L.lights_sw_warnblinker) - (S.L.lights_sw_warnblinker)
{end}

{trigger:cp_licht_unterdeck_toggle}
	1 (L.L.cp_licht_unterdeck_sw) - (S.L.cp_licht_unterdeck_sw)
{end}

{trigger:kw_wipermode_up}
	2 (L.L.pb_limpia) 1 + min (S.L.pb_limpia)
{end}

{trigger:kw_wipermode_dn}
	0 (L.L.pb_limpia) 1 - max (S.L.pb_limpia)
{end}

{trigger:pb_limpia1}
	(L.L.pb_limpia) 0 = (S.L.pb_limpia)
{end}

{trigger:pb_limpia2}
	(L.L.pb_limpia) 2 < 2 * (S.L.pb_limpia)
{end}

{trigger:pb_aire_toggle}
	1 (L.L.pb_aire) - (S.L.pb_aire)
{end}

{trigger:pb_aire_fuerte}
	1 (L.L.pb_aire2) - (S.L.pb_aire2)
{end}

{trigger:pb_aire_mas}
	(L.L.pb_grados) 1 + 30 min (S.L.pb_grados)
	1 (S.L.pb_grados_ve)
{end}

{trigger:pb_aire_menos}
	(L.L.pb_grados) 1 - 16 max (S.L.pb_grados)
	1 (S.L.pb_grados_ve)
{end}

@BOLETOS@'	air conditioning: it brings the saloon to what its screen says; and the rain on the panes, as the game's own buses have it
{macro:pb_clima}
	(L.L.pb_aire) (L.L.elec_busbar_main) * (L.L.engine_on) * (S.L.pb_aire_va)
	(L.L.pb_aire_va) (L.L.pb_aire2) 0.5 < * (S.L.pb_aire_s1)
	(L.L.pb_aire_va) (L.L.pb_aire2) 0.5 > * (S.L.pb_aire_s2)
	(L.L.AI) 0.5 <
	{if}
		(L.L.pb_aire_va)
		{if}
			(L.L.Cabinair_Temp) (L.L.pb_grados) (L.L.Cabinair_Temp) - (L.L.pb_dt) * 0.01 (L.L.pb_aire2) 0.02 * + * + (S.L.Cabinair_Temp)
		{else}
			(L.L.Cabinair_Temp) (L.S.Weather_Temperature) (L.L.Cabinair_Temp) - (L.L.pb_dt) * 0.004 * + (S.L.Cabinair_Temp)
		{endif}
	{endif}
	(L.L.pb_aire) (L.L.elec_busbar_main) * (L.L.pb_aire_era) = ! (L.L.pb_grados_ve) ||
	{if}
		(L.L.pb_aire) (L.L.elec_busbar_main) * (S.L.pb_aire_era)
		0 (S.L.pb_grados_ve)
		(L.L.pb_aire_era)
		{if}
			(L.L.pb_grados) $IntToStr (S.$.pb_pantalla)
		{else}
			"" (S.$.pb_pantalla)
		{endif}
		1 (S.L.Refresh_Strings)
	{endif}
	(L.L.pb_gotas) (L.L.pb_dt) (L.L.PrecipRate) * + 1 min 0 max (S.L.pb_gotas)
	(L.L.pb_gotas_l) (L.L.pb_dt) (L.L.PrecipRate) * + 1 min 0 max (S.L.pb_gotas_l)
	(L.L.pb_lf) 0 > (L.L.elec_busbar_main) &&
	{if}
		(L.L.pb_gotas_l) (L.L.pb_dt) 2.5 * - 0 max (S.L.pb_gotas_l)
	{endif}
{end}

{macro:pb_luces}
	(L.L.lights_sw_pos) 0.5 > (L.L.elec_busbar_main) * (S.L.lights_stand)
	(L.L.lights_sw_pos) 1.5 > (L.L.elec_busbar_main) * (S.L.lights_abbl)
	(L.L.lights_sw_fern) (L.L.lights_abbl) * (S.L.lights_fern)
	(L.L.Brake) 0.03 > (L.L.bremse_halte) || (L.L.AI_Brakelight) 0.5 > || (L.L.elec_busbar_main) * (S.L.lights_bremse)
	(L.L.antrieb_getr_gangvorwahl) 0.5 < (L.L.elec_busbar_main) * (S.L.lights_rueck)
	(L.L.cp_licht_unterdeck_sw) (L.L.elec_busbar_main) * (S.L.pb_salon)
	-1 (L.L.lights_abbl) 2 * + (L.L.lights_fern) - (S.L.Spot_Select)
	(L.L.lights_sw_blinker) 0 = ! (L.L.lights_sw_warnblinker) || (L.L.elec_busbar_main) &&
	{if}
		(L.L.pb_gt) (L.L.pb_dt) (C.L.pb_giro) / + (S.L.pb_gt)
		(L.L.pb_gt) 1 >
		{if}
			0 (S.L.pb_gt)
			(T.L.ev_pb_giro)
		{endif}
		(L.L.pb_gt) 0.5 < (S.L.pb_gon)
	{else}
		0 (S.L.pb_gt)
		0 (S.L.pb_gon)
	{endif}
	(L.L.pb_gon) (L.L.lights_sw_blinker) -0.5 < (L.L.lights_sw_warnblinker) || * (S.L.lights_blinker_l)
	(L.L.pb_gon) (L.L.lights_sw_blinker) 0.5 > (L.L.lights_sw_warnblinker) || * (S.L.lights_blinker_r)
{end}

{macro:pb_tablero}
'	the click of a switch, whichever it was
	(L.L.cp_licht_unterdeck_sw) (L.L.lights_sw_warnblinker) + (L.L.pb_aire) + (L.L.pb_aire2) + (L.L.pb_limpia) + (S.L.pb_suma)
	(L.L.pb_suma) (L.L.pb_suma_era) >
	{if}
		(T.L.ev_pb_boton_si)
	{endif}
	(L.L.pb_suma) (L.L.pb_suma_era) <
	{if}
		(T.L.ev_pb_boton_no)
	{endif}
	(L.L.pb_suma) (S.L.pb_suma_era)
	(L.L.lights_sw_pos) (L.L.lights_sw_fern) 4 * + (S.L.pb_suma)
	(L.L.pb_suma) (L.L.pb_suma_luz) = !
	{if}
		(L.L.pb_suma) (S.L.pb_suma_luz)
		(T.L.ev_pb_luz)
	{endif}
	(L.L.pb_v) (C.L.pb_vel_max) min (S.L.pb_vel)
	(L.L.engine_n) (C.L.pb_rpm_max) min (S.L.pb_rpm)
	(L.L.elec_busbar_main) (L.L.engine_on) 0.5 < * (S.L.pb_bateria)
	(L.L.bremse_feststell) (L.L.elec_busbar_main) * (S.L.pb_t_mano)
	(L.L.haltewunsch) (L.L.elec_busbar_main) * (S.L.pb_t_parada)
	(L.L.elec_busbar_main_sw) (L.L.engine_on) (L.L.engine_starter) || + (S.L.pb_llave)
	(L.L.lights_sw_blinker) -0.5 < (L.L.lights_sw_blinker) 0.5 > 2 * + (S.L.pb_palanca)
	(L.L.antrieb_getr_gangvorwahl) 1.5 > (S.L.pb_sel_d)
	(L.L.antrieb_getr_gangvorwahl) 1 = (S.L.pb_sel_n)
	(L.L.antrieb_getr_gangvorwahl) 0.5 < (S.L.pb_sel_r)
	(L.L.lights_sw_pos) 1.5 > (S.L.pb_sw_bajas)
'	wiper: picture by picture, and it always ends its stroke
	(L.L.elec_busbar_main) (L.L.pb_limpia) 0 > (L.L.pb_lf) 0 > || &&
	{if}
		(L.L.pb_lf) 0 =
		{if}
			(T.L.ev_pb_limpia_va)
		{endif}
		(L.L.pb_lf) 0.5 < (S.L.pb_mitad)
		(L.L.pb_lf) (L.L.pb_dt) 0.45 (L.L.pb_limpia) 1 max * * + (S.L.pb_lf)
		(L.L.pb_mitad) (L.L.pb_lf) 0.5 < ! &&
		{if}
			(T.L.ev_pb_limpia_vuelve)
		{endif}
		(L.L.pb_lf) 1 >
		{if}
			0 (S.L.pb_lf)
		{endif}
	{endif}
	(L.L.pb_lf) (C.L.pb_cuadros) * trunc (S.L.pb_cuadro)
	(L.L.pb_lf) (C.L.pb_cuadros2) * trunc (S.L.pb_cuadro2)
	(L.L.pb_limpia) 0 > (S.L.pb_l1)
	(L.L.pb_limpia) 1 > (S.L.pb_l2)
{end}

{macro:pb_destino}
	(L.L.target_index_int) (L.L.pb_ti_menu) = !
	{if}
		(L.L.target_index_int) (S.L.pb_ti_menu)
		(L.L.pb_ti_menu) 0 >
		{if}
			(L.L.pb_ti_menu) (S.L.pb_ti)
			(M.L.pb_escribe)
		{endif}
	{endif}
	(L.L.AI) 0.5 > (L.L.AI_target_index) (L.L.pb_ti_ia) = ! &&
	{if}
		(L.L.AI_target_index) (S.L.pb_ti_ia)
		(L.L.pb_ti_ia) -0.5 >
		{if}
			(L.L.pb_ti_ia) (S.L.pb_ti)
			(M.L.pb_escribe)
		{endif}
	{endif}
	(L.L.pb_tt) (L.L.pb_dt) + (S.L.pb_tt)
	(L.L.pb_tt) 1 > (L.L.schedule_active) && (L.L.AI) 0.5 < &&
	{if}
		0 (S.L.pb_tt)
		(M.V.GetTTTerminusIndex) (S.L.pb_i)
		(L.L.pb_i) -0.5 > (L.L.pb_i) (L.L.pb_ti_hora) = ! &&
		{if}
			(L.L.pb_i) (S.L.pb_ti_hora)
			(L.L.pb_i) (S.L.pb_ti)
			(M.L.pb_escribe)
		{endif}
	{endif}
{end}

{macro:pb_escribe}
	(L.$.SetLineTo) $RemoveSpaces " " $+ (L.L.pb_ti) 0 (M.V.GetTerminusString) $RemoveSpaces $+ (S.$.pb_cartel)
	1 (S.L.Refresh_Strings)
{end}
)";

const char* const kVars =
    "pb_dt pb_v pb_t pb_nt pb_r pb_marcha pb_gas pb_obj pb_burro pb_pare pb_giros pb_carga pb_f pb_abiertas pb_gt pb_gon pb_salon pb_limpia pb_lf pb_cuadro pb_vel pb_rpm "
    "pb_bateria pb_t_mano pb_t_parada pb_llave pb_palanca pb_sel_d pb_sel_n pb_sel_r pb_sw_bajas pb_ti pb_ti_menu pb_ti_ia pb_ti_hora pb_tt pb_i pb_cero "
    "engine_on engine_n engine_M engine_starter engine_injection_on elec_busbar_main elec_busbar_main_sw antrieb_getr_gangvorwahl bremse_feststell bremse_halte haltewunsch "
    "lights_sw_pos lights_sw_fern lights_sw_blinker lights_sw_warnblinker lights_stand lights_abbl lights_fern lights_bremse lights_rueck lights_blinker_l lights_blinker_r "
    "cp_licht_unterdeck_sw target_index_int AI_target_index AI_Scheduled_AtStation AI_Scheduled_AtStation_Side articulation_0_alpha articulation_0_beta articulation_1_alpha articulation_1_beta "
    "pb_cambio pb_pide pb_solo pb_toma pb_palanca_n pb_cuadro2 pb_l1 pb_l2 pb_aire pb_aire2 pb_aire_va pb_aire_s1 pb_aire_s2 pb_aire_era pb_grados pb_grados_ve pb_gotas pb_gotas_l pb_uno pb_pedal pb_suma pb_suma_era pb_suma_luz pb_mitad";

struct In {
    BusImportOptions opt;
    Progress& pr;
    In(const BusImportOptions& o, Progress& p) : opt(o), pr(p) {}

    Mod mod;
    fs::path dir;
    bool created = false;
    std::vector<Mesh3> meshes;            // of all its models
    std::vector<Mat3> mats;
    double mid[3]{};                      // each part's middle: its own origin
    double wide = 2.5, lo[3]{1e9, 1e9, 1e9}, hi[3]{-1e9, -1e9, -1e9}, top = 3;
    std::set<std::string> vars;           // those this bus's pieces bring along
    std::string toggles;                  // and their triggers

    void stage(const char* s, float f) {
        pr.frac = f;
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.stage = tr_lit(s);
    }
    void note(std::string s) {
        std::lock_guard<std::mutex> lk(pr.mu);
        pr.notes.push_back(std::move(s));
    }
    [[nodiscard]] V3 put(const V3& p, int part, bool body = true) const { return {p.x, p.y - mid[part], p.z + (body ? kSag : 0)}; }

    // ---- pictures ----
    struct Pic {
        std::string file;
        bool clear = false;
    };
    std::map<std::string, Pic> made; // (where from, and whether it is seen through)
    std::set<std::string> taken;
    std::set<std::string> no_picture; // the names, each once
    fs::path find(const std::string& name) const {
        const auto n = named(name).filename();
        if (n.empty()) return {};
        for (const auto& d : {mod.pictures, mod.skins, mod.base})
            for (const auto& f : {d / n, d / (n.stem().wstring() + L".png")})
                if (is_file(f)) return f;
        return {};
    }
    Pic convert(const fs::path& from, bool alpha, const std::string& as = {}) {
        const std::string key = path_utf8(from) + (alpha ? "|a" : "|");
        if (as.empty())
            if (const auto it = made.find(key); it != made.end()) return it->second;
        const auto im = load_rgba(from);
        if (!im.ok()) {
            no_picture.insert(lower(path_utf8(from.filename())));
            return made[key] = {"pb_gris.dds", false};
        }
        const bool clear = alpha && see_through(im);
        std::string nm = as;
        if (nm.empty()) {
            const auto stem = file_stem(clean_name(path_utf8(from.stem())));
            nm = stem;
            for (int i = 2; !taken.insert(lower(nm)).second; ++i) nm = stem + "_" + std::to_string(i);
            nm += ".dds";
        }
        if (!save_dds(dir / "Texture" / fs::u8path(nm), im, clear)) no_write();
        const Pic r{nm, clear};
        if (as.empty()) made[key] = r;
        return r;
    }
    Pic picture(int mat, bool alpha) {
        const Mat3 none;
        const Mat3& m = mat >= 0 && static_cast<std::size_t>(mat) < mats.size() ? mats[static_cast<std::size_t>(mat)] : none;
        if (!m.texture.empty())
            if (const auto f = find(m.texture); !f.empty()) return convert(f, alpha);
        // (the pictures the game draws itself - signs, mirrors, the reverse camera - are in no file)
        if (const auto t = lower(path_utf8(named(m.texture).filename())); !t.empty() && t != "none" && t.rfind("matrix_", 0) != 0 && t.rfind("reflexion", 0) != 0 && t.rfind("reverse", 0) != 0) no_picture.insert(t);
        char n[24];
        std::snprintf(n, sizeof(n), "pb_%02x%02x%02x.dds", m.rgb[0], m.rgb[1], m.rgb[2]);
        if (auto& r = made[n]; r.file.empty()) {
            plain(n, m.rgb[0], m.rgb[1], m.rgb[2]);
            r = {n, false};
        }
        return made[n];
    }
    void plain(const std::string& nm, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
        Rgba im;
        im.w = im.h = 8;
        for (int i = 0; i < 64; ++i)
            for (const auto c : {r, g, b, std::uint8_t{255}}) im.px.push_back(c);
        if (!save_dds(dir / "Texture" / nm, im, false)) no_write();
    }

    // ---- pieces ----
    struct Pile { // one .o3d
        o3d::WritableMesh m;
        std::map<std::string, int> mats;
        std::map<std::array<int, 7>, std::uint32_t> have;
        std::string material, tail; // what follows each [matl], and the mesh
        bool clear = false, big = false;
    };
    using Key = std::tuple<int, int, bool, std::string, std::string>; // part, order, big, material, tail
    std::map<Key, std::vector<Pile>> piles;

    static std::string anim(const V3& o, const std::string& turn, const char* kind, const std::string& var, double k) {
        return "\n[newanim]\norigin_trans\n" + num(o.x) + "\n" + num(o.y) + "\n" + num(o.z) + "\n" + turn + kind + "\n" + var + "\n" + num(k) + "\n";
    }
    static std::string upright() { return "origin_rot_y\n90\n"; } // (turns about the upright axis, clockwise from above)
    // about any axis, given as (right, up, ahead)
    static std::string about(double x, double up, double ahead) {
        const double n = (std::max)(1e-9, std::sqrt(x * x + up * up + ahead * ahead));
        const double b = std::acos((std::clamp)(x / n, -1.0, 1.0)), a = std::hypot(up, ahead) < 1e-6 ? 0 : std::atan2(ahead, up);
        return "origin_rot_x\n" + num(a * 180 / kPi) + "\norigin_rot_y\n" + num(b * 180 / kPi) + "\n";
    }
    static std::string shown(const std::string& var, int when) { return "\n[visible]\n" + var + "\n" + std::to_string(when) + "\n"; }
    static std::string touch(const std::string& trigger) { return "\n[mouseevent]\n" + trigger + "\n"; }

    void add(const Mesh3& m, const std::vector<std::size_t>* only, int part, bool body, bool alpha, const std::string& material, const std::string& tail, const Pic* forced, bool mirror) {
        std::vector<V3> fn(m.t.size());
        std::map<std::array<int, 3>, std::vector<std::uint32_t>> at; // corners in the same place: smoothed together
        const auto key = [&](const V3& v) { return std::array<int, 3>{static_cast<int>(std::lround(v.x * 5000)), static_cast<int>(std::lround(v.y * 5000)), static_cast<int>(std::lround(v.z * 5000))}; };
        V3 a{1e9, 1e9, 1e9}, b{-1e9, -1e9, -1e9};
        for (const auto& v : m.v) a = {(std::min)(a.x, v.x), (std::min)(a.y, v.y), (std::min)(a.z, v.z)}, b = {(std::max)(b.x, v.x), (std::max)(b.y, v.y), (std::max)(b.z, v.z)};
        const bool big = std::hypot(b.x - a.x, b.y - a.y, b.z - a.z) > 0.8;
        for (std::size_t i = 0; i < m.t.size(); ++i) {
            const V3 &p = m.v[m.t[i][0]], &q = m.v[m.t[i][1]], &r = m.v[m.t[i][2]];
            const V3 u{q.x - p.x, q.y - p.y, q.z - p.z}, w{r.x - p.x, r.y - p.y, r.z - p.z};
            fn[i] = {u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z, u.x * w.y - u.y * w.x};
            for (const auto c : m.t[i]) at[key(m.v[c])].push_back(static_cast<std::uint32_t>(i));
        }
        const auto len = [](const V3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); };
        const std::size_t n = only ? only->size() : m.t.size();
        for (std::size_t w = 0; w < n; ++w) {
            const std::size_t i = only ? (*only)[w] : w;
            const double fl = len(fn[i]);
            if (fl < 1e-12) continue;
            const Pic pic = forced ? *forced : picture(i < m.mat.size() ? m.mat[i] : -1, alpha);
            std::string mt = material;
            if (pic.clear) mt += "\n[matl_alpha]\n2\n";
            auto& v = piles[{part, has(mt, "pb_gotas") ? 2 : pic.clear ? 1 : 0, big, mt, tail}];
            if (v.empty() || v.back().m.vertices.size() > 60000) {
                v.emplace_back();
                v.back().material = mt, v.back().tail = tail, v.back().clear = pic.clear, v.back().big = big;
            }
            auto& p = v.back();
            const auto [mi, fresh] = p.mats.try_emplace(pic.file, static_cast<int>(p.m.materials.size()));
            if (fresh) {
                o3d::Material q;
                q.texture = pic.file;
                for (float& x : q.fixed.diffuse) x = 1.f;
                for (float& x : q.fixed.specular) x = 0.2f;
                q.fixed.power = 25.f;
                p.m.materials.push_back(q);
            }
            o3d::TriangleU32 t{};
            t.material = static_cast<std::uint16_t>(mi->second);
            std::uint32_t* to[3] = {&t.i0, &t.i1, &t.i2};
            for (std::size_t j = 0; j < 3; ++j) {
                const std::uint32_t vi = m.t[i][j];
                V3 s;
                for (const auto f : at[key(m.v[vi])])
                    if (const double gl = len(fn[f]); gl > 1e-12 && fn[f].x * fn[i].x + fn[f].y * fn[i].y + fn[f].z * fn[i].z > 0.7 * fl * gl) s = {s.x + fn[f].x, s.y + fn[f].y, s.z + fn[f].z};
                const double sl = (std::max)(len(s), 1e-15);
                s = {s.x / sl, s.y / sl, s.z / sl};
                float uv[2]{};
                if (mirror) // (the camera's picture looks back: its left is the mirror's right)
                    uv[0] = static_cast<float>((b.x - m.v[vi].x) / (std::max)(1e-3, b.x - a.x)), uv[1] = static_cast<float>((b.z - m.v[vi].z) / (std::max)(1e-3, b.z - a.z));
                else if (!m.uv.empty()) uv[0] = m.uv[vi].u, uv[1] = 1.f - m.uv[vi].v;
                const V3 q = put(m.v[vi], part, body);
                const std::array<int, 7> id{static_cast<int>(std::lround(q.x * 10000)), static_cast<int>(std::lround(q.y * 10000)), static_cast<int>(std::lround(q.z * 10000)),
                                            static_cast<int>(std::lround(s.x * 40)) * 10000 + static_cast<int>(std::lround(s.y * 40)) * 100 + static_cast<int>(std::lround(s.z * 40)),
                                            static_cast<int>(std::lround(uv[0] * 8192)), static_cast<int>(std::lround(uv[1] * 8192)), mi->second};
                const auto [h, now] = p.have.try_emplace(id, static_cast<std::uint32_t>(p.m.vertices.size()));
                if (now) {
                    o3d::Vertex o{};
                    o.position[0] = static_cast<float>(q.x), o.position[1] = static_cast<float>(q.y), o.position[2] = static_cast<float>(q.z);
                    o.normal[0] = static_cast<float>(s.x), o.normal[1] = static_cast<float>(s.y), o.normal[2] = static_cast<float>(s.z);
                    o.uv[0] = uv[0], o.uv[1] = uv[1];
                    p.m.vertices.push_back(o);
                }
                *to[j] = h->second;
            }
            p.m.triangles.push_back(t);
        }
    }

    // A piece that lights up: the picture with everything lit, over the plain one, as strong as the variable.
    std::string lit(const char* key, const std::string& var) {
        const auto n = mod.ini.get("specialtextures", key);
        const auto f = n.empty() ? fs::path() : find(n);
        return f.empty() ? std::string() : "\n[matl_lightmap]\n" + convert(f, false).file + "\n" + var + "\n";
    }
    static V3 centre(const Mesh3& m) {
        V3 a{1e9, 1e9, 1e9}, b{-1e9, -1e9, -1e9};
        for (const auto& v : m.v) a = {(std::min)(a.x, v.x), (std::min)(a.y, v.y), (std::min)(a.z, v.z)}, b = {(std::max)(b.x, v.x), (std::max)(b.y, v.y), (std::max)(b.z, v.z)};
        return {(a.x + b.x) / 2, (a.y + b.y) / 2, (a.z + b.z) / 2};
    }
    static int digits(const std::string& s, std::size_t at, std::size_t* end = nullptr) { // -1: none there
        int v = -1;
        while (at < s.size() && s[at] >= '0' && s[at] <= '9' && v < 100000) v = (v < 0 ? 0 : v) * 10 + (s[at++] - '0');
        if (end) *end = at;
        return v;
    }

    struct Mark { // where somebody walks
        char side = 'r';
        int door = 1;
        char way = 'a';
        int no = 0;
        V3 at;
    };
    struct Spot {
        V3 at;
        double yaw = 0;
        bool sits = false;
        int part = 0;
    };
    std::vector<Mark> marks;
    std::vector<Spot> spots;
    bool display = false, had_auto = false;
    int frames = 0, frames2 = 0, mirrors = 0, plain_mirrors = 0;
    bool back_screen = false, screen = false, air = false;
    std::set<int> skins_used;

    // _r1a8_: true when the name has one
    static bool walk(const std::string& n, Mark& k) {
        for (std::size_t i = 0; i + 4 < n.size(); ++i) {
            if (n[i] != '_' || (n[i + 1] != 'r' && n[i + 1] != 'l')) continue;
            std::size_t z = 0, e = 0;
            const int d = digits(n, i + 2, &z);
            if (d < 1 || d > 6 || z >= n.size() || n[z] < 'a' || n[z] > 'z') continue;
            const int no = digits(n, z + 1, &e);
            if (no < 0 || (e < n.size() && n[e] != '_' && n[e] != '.')) continue;
            k.side = n[i + 1], k.door = d, k.way = n[z], k.no = no;
            return true;
        }
        return false;
    }

    const Door* door(char side, int no) const {
        for (const auto& d : mod.doors)
            if (d.side == side && d.no == no) return &d;
        return nullptr;
    }

    // Switches with two pieces, one for each way: whose variable, whose trigger.
    void pieces() {
        for (const auto& m : meshes)
            if (const auto n = "_" + lower(m.name) + "_"; has(n, "_autogear_")) had_auto = true;
            else if (const auto at = n.find("_mirror"); at != std::string::npos) mirrors = (std::max)(mirrors, (std::min)(3, digits(n, at + 7)));
            else if (has(n, "_reverse_camera_screen_") && section(mod.ini, "reversecamera")) back_screen = true;
        if (mirrors < 0) mirrors = 0;
        plain_mirrors = mirrors;
        if (back_screen) ++mirrors; // (the last of the cameras)
        struct Two {
            const char *name, *var, *trigger;
        };
        static constexpr Two kTwo[] = {{"_parking_brake_", "bremse_feststell", "parking_brake_toggle"}, {"_autogear_d_", "pb_sel_d", "automatic_D"}, {"_autogear_n_", "pb_sel_n", "automatic_N"},
                                       {"_autogear_r_", "pb_sel_r", "automatic_R"}, {"_btlowbeam_", "pb_sw_bajas", "kw_scheinwerfer_toggle"}, {"_bthighbeam_", "lights_sw_fern", "kw_fernlicht_toggle"},
                                       {"_bthazardlight_", "lights_sw_warnblinker", "blinker_warn_toggle"}, {"_btwipers1fast_", "pb_l2", "pb_limpia2"}, {"_btwipers2fast_", "pb_l2", "pb_limpia2"}, {"_btwipers1_", "pb_l1", "pb_limpia1"}, {"_btwipers2_", "pb_l1", "pb_limpia1"},
                                       {"_btalldoors_", "pb_abiertas", "bus_doorfront5"}, {"_btlight1_", "cp_licht_unterdeck_sw", "cp_licht_unterdeck_toggle"},
                                       {"_btlight2_", "cp_licht_unterdeck_sw", "cp_licht_unterdeck_toggle"}, {"_btlight3_", "cp_licht_unterdeck_sw", "cp_licht_unterdeck_toggle"}};
        struct Lamp {
            const char *name, *key, *var;
        };
        static constexpr Lamp kLamps[] = {{"_cockpit_blinkers_combined_", "cockpitlightson", "pb_gon"}, {"_cockpit_left_blinker_", "cockpitlightson", "lights_blinker_l"}, {"_cockpit_right_blinker_", "cockpitlightson", "lights_blinker_r"},
                                          {"_cockpit_battery_", "cockpitlightson", "pb_bateria"}, {"_cockpit_handbrake_", "cockpitlightson", "pb_t_mano"}, {"_cockpit_low_beam_", "cockpitlightson", "lights_abbl"},
                                          {"_cockpit_high_beam_", "cockpitlightson", "lights_fern"}, {"_cockpit_stop_request_", "cockpitlightson", "pb_t_parada"}, {"_cockpit_brake_", "cockpitlightson", "lights_bremse"},
                                          {"_cockpit_panel_", "cockpitbackgroundon", "lights_stand"}, {"_tex_electric_", "externallightson", "elec_busbar_main"}, {"_tex_external_lights_", "externallightson", "lights_stand"},
                                          {"_tex_high_beam_", "externallightson", "lights_fern"}, {"_tex_low_beam_", "externallightson", "lights_stand"}, {"_tex_left_blinker_", "externallightson", "lights_blinker_l"},
                                          {"_tex_right_blinker_", "externallightson", "lights_blinker_r"}, {"_tex_reverse_", "externallightson", "lights_rueck"}, {"_tex_brake", "externallightson", "lights_bremse"},
                                          {"_tex_light_", "internallightson", "pb_salon"}, {"_tex_stop_request_", "stoprequestlightson", "pb_t_parada"}, {"_multiplex_mscreenstoprequest_", "multiplexactive", "pb_t_parada"}, {"_multiplex_mlight", "multiplexactive", "pb_salon"},
                                          {"_multiplex_mwiper1fast_", "multiplexactive", "pb_l2"}, {"_multiplex_mwiper", "multiplexactive", "pb_l1"}, {"_multiplex_mfan", "multiplexactive", "pb_aire_va"},
                                          {"_multiplex_", "multiplexon", "elec_busbar_main"}};
        const double steer = (std::clamp)(real(mod.engine.get("steering", "max_steer_angle"), 35), 15.0, 60.0) * kPi / 180;
        std::size_t done = 0;
        for (const auto& m : meshes) {
            if (++done % 32 == 0) pr.frac = 0.25f + 0.45f * static_cast<float>(done) / static_cast<float>(meshes.size());
            if (pr.cancel) return;
            std::string n = "_" + lower(m.name) + "_";
            std::replace(n.begin(), n.end(), ' ', '_');
            int part = mod.part_of(n);
            const V3 c = centre(m);
            // what nobody sees
            if (Mark k; walk(n, k)) {
                k.at = c;
                marks.push_back(k);
                continue;
            }
            if (has(n, "_sit_") || has(n, "_stand_")) {
                const double yaw = has(n, "_rot90_") ? 90 : has(n, "_rot-90_") ? 270 : has(n, "_rot180_") ? 180 : 0;
                spots.push_back({c, yaw, has(n, "_sit_"), part});
                continue;
            }
            if (has(n, "collider")) continue;
            if (has(n, "_reverse_camera_screen_")) { // lit while it goes backwards
                if (!back_screen) continue;
                const Pic q{mirrors == 1 ? "reflexion.bmp" : "reflexion" + std::to_string(mirrors) + ".bmp", false};
                add(m, nullptr, part, true, false, {}, shown("pb_sel_r", 1), &q, false);
                continue;
            }
            bool alpha = has(n, "transparent_") || has(n, "_windows_");
            std::string mt, tail;
            if (has(n, "_windows_wet")) { // drops on the glass, as strong as it has rained; the wiper takes its own
                if (m.mat.empty() || !picture(m.mat[0], true).clear) continue;
                alpha = true;
                mt += std::string("\n[alphascale]\n") + (has(n, "_windows_wetorclear") ? "pb_gotas_l" : "pb_gotas") + "\n\n[matl_noZwrite]\n";
            }
            // mirrors: the picture the game draws of what its camera sees
            if (const auto at = n.find("_mirror"); at != std::string::npos)
                if (const int k = digits(n, at + 7); k >= 1 && k <= 3) {
                    const Pic p{k == 1 ? "reflexion.bmp" : "reflexion" + std::to_string(k) + ".bmp", false};
                    mirrors = (std::max)(mirrors, k);
                    add(m, nullptr, part, true, false, {}, {}, &p, true);
                    continue;
                }
            if (has(n, "_display_front_") || has(n, "_display_back_") || has(n, "_scroll_panel") || has(n, "_old_display_")) {
                const Pic p{"pb_cartel.dds", false};
                display = true;
                add(m, nullptr, part, true, false, "\n[useTextTexture]\n0\n\n[matl_alpha]\n2\n", {}, &p, false);
                continue;
            }
            // wheels
            if (const auto at = n.find("_wheel_"); at != std::string::npos && !has(n, "_steering_wheel_")) {
                std::string w = n.substr(at + 7);
                const bool still = w.starts_with("caliper_"), only_up = w.starts_with("suspension_");
                if (still) w.erase(0, 8);
                if (only_up) w.erase(0, 11);
                if (w.size() >= 2 && (w[0] == 'f' || w[0] == 'r') && (w[1] == 'l' || w[1] == 'r')) {
                    std::size_t close_ = 0;
                    for (std::size_t i = 1; i < mod.axles.size(); ++i)
                        if (std::fabs(mod.axles[i].y - c.y) < std::fabs(mod.axles[close_].y - c.y)) close_ = i;
                    const auto& ax = mod.axles[close_];
                    part = ax.part;
                    const std::string q = std::to_string((std::min<std::size_t>)(close_, 3)) + // (the game has names for four; a fifth one rolls with the last)
                                           (w[1] == 'r' ? "_R" : "_L");
                    const V3 o = put({w[1] == 'r' ? ax.x : -ax.x, ax.y, ax.z}, part, false);
                    if (!still && !only_up) tail += anim(o, {}, "anim_rot", "Wheel_Rotation_" + q, 180 / kPi);
                    tail += "\n[newanim]\norigin_rot_y\n-90\nanim_trans\nAxle_Suspension_" + q + "\n1\n";
                    if (ax.steers && !only_up) tail += anim(o, upright(), "anim_rot", "Axle_Steering_" + q, 180 / kPi);
                    const Pic* f = nullptr;
                    Pic skin;
                    if (const int k = skin_of(n); k > 0) skin = {skin_file(k), false}, f = &skin;
                    add(m, nullptr, part, false, alpha, mt, tail, f, false);
                    continue;
                }
            }
            // doors
            bool ramp = false;
            for (const char side : {'r', 'l'})
                if (const auto at = n.find(std::string("_") + side + "door_"); at != std::string::npos) {
                    std::size_t e = 0;
                    const int d = digits(n, at + 7, &e), l = e < n.size() && n[e] == 'x' ? digits(n, e + 1) : 1;
                    if (const auto* o = door(side, d)) {
                        part = o->part;
                        if (has(n, "_ramp_on_") || has(n, "_ramp_off_")) { // (it drops all at once, as in the game)
                            tail += shown("pb_abre_" + std::to_string(o->first), has(n, "_ramp_on_") ? 1 : 0), ramp = true;
                            break;
                        }
                        const auto it = o->leaf.count(l) ? o->leaf.find(l) : o->leaf.begin();
                        if (it != o->leaf.end()) tail += anim(put(it->second.first, part), upright(), "anim_rot", "door_" + std::to_string(o->first), it->second.second);
                    }
                    break;
                }
            // the cab's turning pieces: drawn lying flat, and leant by the game as their text says
            Mesh3 leant;
            const Mesh3* drawn = &m;
            const auto turning = [&](const char* sec, const std::string& var, double k) {
                const auto* s = section(mod.model, sec);
                if (!s) return;
                const double rx = value(*s, "rotx") * kPi / 180, ry = value(*s, "roty") * kPi / 180, rz = value(*s, "rotz") * kPi / 180;
                double x = 0, u = 1, a = 0; // its own upright axis, unless it says another
                if (value(*s, "rotate_on_x") > 0.5) x = 1, u = 0;
                else if (value(*s, "rotate_on_z") > 0.5) a = 1, u = 0;
                const auto spin = [](double& p, double& q, double r) { // p towards q
                    const double c0 = std::cos(r), s0 = std::sin(r), p0 = p * c0 - q * s0;
                    q = p * s0 + q * c0, p = p0;
                };
                spin(x, u, rz), spin(u, a, rx), spin(a, x, ry); // Unity: Z, then X, then Y
                const V3 o = place(*s);
                leant = m, drawn = &leant;
                for (auto& v : leant.v) {
                    double px = v.x - o.x, pu = v.z - o.z, pa = v.y - o.y;
                    spin(px, pu, rz), spin(pu, pa, rx), spin(pa, px, ry);
                    v = {o.x + px, o.y + pa, o.z + pu};
                }
                tail += anim(put(place(*s), part), about(x, u, a), "anim_rot", var, k);
            };
            if (has(n, "_steering_wheel_")) {
                const auto* s = section(mod.model, "steering_wheel");
                turning("steering_wheel", "Axle_Steering_0_L", (s ? (std::clamp)(value(*s, "totalturningangle", 900), 200.0, 2400.0) : 900) / 2 / steer);
            }
            if (has(n, "_speed_")) turning("speed", "pb_vel", value_of("speed", "maxangle", 258) / (std::max)(1.0, value_of("speed", "maxvalue", 130))), mt += lit("pointerslightson", "lights_stand");
            if (has(n, "_rpm_")) turning("rpm", "pb_rpm", value_of("rpm", "maxangle", 263) / (std::max)(1.0, value_of("rpm", "maxvalue", 2600))), mt += lit("pointerslightson", "lights_stand");
            // wipers: a piece for each moment
            if (const auto at = n.find("_wipers1_"); at != std::string::npos)
                if (const int k = digits(n, at + 9); k >= 0) frames = (std::max)(frames, k + 1), tail += shown("pb_cuadro", k);
            if (const auto at = n.find("_wipers2_"); at != std::string::npos)
                if (const int k = digits(n, at + 9); k >= 0) frames2 = (std::max)(frames2, k + 1), tail += shown("pb_cuadro2", k);
            if (const auto at = n.find("_key_"); at != std::string::npos && (has(n, "_key_off_") || has(n, "_key_stage")))
                tail += shown("pb_llave", has(n, "_key_off_") ? 0 : has(n, "_key_stage1_") ? 1 : 2) + touch("kw_m_enginestart");
            if (has(n, "_blinkers_button_")) tail += shown("pb_palanca", has(n, "_button_l_") ? 1 : has(n, "_button_r_") ? 2 : 0);
            // the gear lever: the manual one's pieces, or the automatic one's buttons
            if (const auto at = n.find("_manualgear"); at != std::string::npos) {
                if (!mod.manual && (had_auto || !has(n, "_manualgearn_"))) continue;
                if (mod.manual) {
                    const int k = has(n, "_manualgearr_") ? 7 : has(n, "_manualgearn_") ? 0 : digits(n, at + 11);
                    if (k < 0) continue;
                    tail += shown("pb_palanca_n", k) + touch("gear_up");
                }
            }
            if (mod.manual && has(n, "_autogear_")) continue;
            static constexpr std::pair<const char*, const char*> kAir[] = {{"_airconditioner_button1_", "pb_aire_toggle"}, {"_airconditioner_button2_", "pb_aire_fuerte"}, {"_airconditioner_up_", "pb_aire_mas"}, {"_airconditioner_down_", "pb_aire_menos"}};
            for (const auto& [k, t] : kAir)
                if (has(n, k)) tail += touch(t), air = true;
            // pairs of pieces, _on_ and _off_
            bool pair = ramp;
            const bool on = has(n, "_on_"), off = has(n, "_off_");
            for (const auto& t : kTwo)
                if (!pair && (on || off) && has(n, t.name)) tail += shown(t.var, on ? 1 : 0) + touch(t.trigger), pair = true;
            for (const char side : {'r', 'l'})
                if (const auto at = n.find(std::string("_") + side + "doorbutton"); !pair && (on || off) && at != std::string::npos)
                    if (const auto* d = door(side, digits(n, at + 12))) tail += shown("pb_abre_" + std::to_string(d->first), on ? 1 : 0) + touch(trigger_of(*d)), pair = true;
            if (!pair && (on || off) && !has(n, "_key_") && !has(n, "_blinkers_button_")) {
                const auto end = n.find(on ? "_on_" : "_off_");
                // what comes before it, up to where the name starts: _vent1_on_ -> vent1, _driver_window_off_ -> driver_window
                static constexpr const char* kKnown[] = {"driver_window", "passenger_windows_front", "passenger_windows_back", "switch_left_doors", "btdifferential_lock", "btretarder", "sunshade"};
                std::string who;
                for (const auto* k : kKnown)
                    if (who.empty() && end >= std::string_view(k).size() && n.compare(end - std::string_view(k).size(), std::string_view(k).size(), k) == 0) who = k;
                if (who.empty())
                    if (const auto from = n.rfind('_', end ? end - 1 : 0); from != std::string::npos) who = n.substr(from + 1, end - from - 1);
                if (who.starts_with("click")) who = "anim" + who.substr(5); // (its button moves the piece of the same number)
                const bool plain_name = !who.empty() && who.size() < 40 && std::all_of(who.begin(), who.end(), [](char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_'; });
                if (plain_name) {
                    const std::string v = "pb_x_" + who;
                    if (vars.insert(v).second) toggles += "{trigger:pb_t_" + who + "}\n\t1 (L.L." + v + ") - (S.L." + v + ")\n{end}\n\n";
                    tail += shown(v, on ? 1 : 0) + touch("pb_t_" + who);
                } else if (on) continue;
            }
            for (const auto& l : kLamps)
                if (has(n, l.name)) {
                    mt += lit(l.key, l.var);
                    break;
                }
            // the folding bellows: cut in rings that turn a little more each, half of them on each part
            if (const int k = has(n, "_articulation2_") ? 1 : 0; has(n, "_articulation") && k + 1 < mod.parts) {
                bellows(m, n, k, alpha, mt);
                continue;
            }
            if (has(n, "_ref0")) mt += "\n[matl_envmap]\npb_cielo.dds\n0.12\n";
            else if (has(n, "_glass0")) mt += "\n[matl_envmap]\npb_cielo.dds\n0.25\n", alpha = true;
            if (has(n, "_emissive_") && !m.mat.empty()) mt += "\n[matl_nightmap]\n" + picture(m.mat[0], false).file + "\n";
            const Pic* f = nullptr;
            Pic skin;
            if (const int k = skin_of(n); k > 0) skin = {skin_file(k), false}, f = &skin;
            add(*drawn, nullptr, part, true, alpha, mt, tail, f, false);
        }
    }
    // A flat plate facing (right, up, ahead)-wise where its text says: `o` its lower left corner, `u` along it, `w` up it.
    static Mesh3 plate(const V3& o, const V3& u, const V3& w, float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1) {
        Mesh3 m;
        const auto sum = [](const V3& a, const V3& b) { return V3{a.x + b.x, a.y + b.y, a.z + b.z}; };
        m.v = {o, sum(o, u), sum(sum(o, u), w), sum(o, w)};
        m.uv = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
        m.t = {{0, 1, 2}, {0, 2, 3}};
        m.mat = {-1, -1};
        return m;
    }
    V3 sale;              // where the tickets come out
    bool sells = false;
    void extras() {
        // the air conditioning's temperature, where the game draws it
        if (const auto* q = section(mod.ini, "air_conditioner"); q && value(*q, "enabled", 1) > 0.5) {
            const V3 o = place(*q);
            const double tip = value(*q, "rotx") * kPi / 180, k = (std::clamp)(value(*q, "scalex", 0.0025) * 20, 0.03, 0.1);
            const Pic p{"pb_cartel.dds", false};
            screen = air = true;
            add(plate({o.x, o.y - 0.003, o.z}, {k, 0, 0}, {0, std::sin(tip) * k * 0.4, std::cos(tip) * k * 0.4}), nullptr, 0, true, false, "\n[useTextTexture]\n1\n\n[matl_alpha]\n2\n", {}, &p, false);
        }
        if (mod.truck) return;
        // a ticket machine of Feditor's own at the driver's right: six tickets, and six coins to give change with
        V3 eye{-0.7, hi[0] - 1.1, 1.9};
        if (const auto* h = section(mod.ini, "posdriverhead")) eye = place(*h);
        const double right = eye.x < 0 ? 1 : -1;
        sale = {eye.x + 0.52 * right, eye.y + 0.18, eye.z - 0.42}, sells = true;
        rg::Image im;
        im.w = 512, im.h = 256;
        im.bgr.assign(512 * 256 * 3, 38);
        const rg::Rgb ink{240, 240, 232};
        for (int i = 0; i < 12; ++i) {
            const int x = (i % 6) * 85 + 4, y = (i / 6) * 128 + 6;
            for (int b = y; b < y + 114; ++b)
                for (int a = x; a < x + 77; ++a) {
                    auto* q = &im.bgr[static_cast<std::size_t>(b * 512 + a) * 3];
                    q[0] = i < 6 ? 120 : 50, q[1] = i < 6 ? 84 : 92, q[2] = i < 6 ? 40 : 128;
                }
            (void)rg::draw_text(im, (i < 6 ? "" : "$") + std::to_string(i % 6 + 1), x + 10, y + 57, x + 75, 52, true, &ink);
        }
        Rgba g;
        g.w = 512, g.h = 256;
        for (std::size_t i = 0; i < im.bgr.size(); i += 3) g.px.insert(g.px.end(), {im.bgr[i + 2], im.bgr[i + 1], im.bgr[i], 255});
        if (!save_dds(dir / "Texture" / "pb_boletera.dds", g, false)) no_write();
        const Pic keys{"pb_boletera.dds", false}, box{"pb_gris.dds", false};
        const double w = 0.21, d = 0.1, up = 0.05; // it slopes towards whoever drives
        const V3 o{sale.x - w / 2, sale.y - d / 2, sale.z};
        for (int i = 0; i < 12; ++i) {
            const float u = static_cast<float>(i % 6) / 6.f, v = i < 6 ? 0.5f : 0.f;
            const double b = i < 6 ? 0.5 : 0;
            add(plate({o.x + w * (i % 6) / 6, o.y + d * b, o.z + up * b}, {w / 6, 0, 0}, {0, d / 2, up / 2}, u, v, u + 1.f / 6, v + 0.5f), nullptr, 0, true, false, {}, touch((i < 6 ? "pb_boleto_" : "pb_vuelto_") + std::to_string(i % 6 + 1)), &keys, false);
        }
        const double h = 0.06;
        for (const auto& q : {plate({o.x, o.y, o.z - h}, {w, 0, 0}, {0, 0, h}), plate({o.x + w, o.y + d, o.z - h}, {-w, 0, 0}, {0, 0, h + up}), plate({o.x, o.y + d, o.z - h}, {0, -d, 0}, {0, 0, h + up}), plate({o.x + w, o.y, o.z - h}, {0, d, 0}, {0, 0, h + up})})
            add(q, nullptr, 0, true, false, {}, {}, &box, false);
    }
    double value_of(const char* sec, const char* key, double other) const { return real(mod.model.get(sec, key), other); }
    static std::string trigger_of(const Door& d) {
        if (d.side == 'r') {
            if (d.no == 1) return "bus_doorfront0";
            if (d.no == 2) return "bus_doorfront1";
            if (d.no == 3) return "bus_dooraft";
        }
        return std::string("pb_puerta_") + (d.side == 'r' ? "der_" : "izq_") + std::to_string(d.no);
    }
    static int skin_of(const std::string& n) {
        const auto at = n.find("_skin0");
        return at == std::string::npos ? 0 : (std::max)(0, digits(n, at + 5));
    }
    std::string skin_file(int k) {
        skins_used.insert(k);
        return "pb_pintura_" + std::to_string(k) + ".dds";
    }
    void bellows(const Mesh3& m, const std::string& n, int joint, bool alpha, const std::string& mt) {
        constexpr int kRings = 12;
        const auto edge = [&](const char* s, double other) {
            const auto* q = section(mod.ini, s);
            return q ? value(*q, "posz", other) : other;
        };
        const std::string name = "articulation" + std::to_string(joint + 1), var = "articulation_" + std::to_string(joint);
        double y1 = edge((name + "_start").c_str(), mod.joint[joint] + 0.75), y0 = edge((name + "_end").c_str(), mod.joint[joint] - 0.75);
        if (y1 < y0) std::swap(y0, y1);
        std::array<std::vector<std::size_t>, kRings * 2> ring;
        const bool middle = has(n, "_" + name + "_middle_");
        for (std::size_t i = 0; i < m.t.size(); ++i) {
            const double y = (m.v[m.t[i][0]].y + m.v[m.t[i][1]].y + m.v[m.t[i][2]].y) / 3;
            int k = middle ? kRings - 1 : static_cast<int>(std::floor((y1 - y) / (std::max)(0.1, y1 - y0) * kRings * 2));
            ring[static_cast<std::size_t>((std::clamp)(k, 0, kRings * 2 - 1))].push_back(i);
        }
        for (int k = 0; k < kRings * 2; ++k) {
            const auto& r = ring[static_cast<std::size_t>(k)];
            if (r.empty()) continue;
            const int part = joint + (k < kRings ? 0 : 1);
            const double share = (k + 0.5) / (kRings * 2), turn = middle ? 0.5 : k < kRings ? share : -(1 - share);
            const V3 o = joint_at(joint, part);
            add(m, &r, part, true, alpha, mt, anim(o, {}, "anim_rot", var + "_beta", turn) + anim(o, "origin_rot_y\n-90\n", "anim_rot", var + "_alpha", turn), nullptr, false);
        }
    }

    // ---- the lamps' glow ----
    std::string glows[3], rooms[3], spots_cfg;
    void lamps() {
        struct Glow {
            V3 at;
            double size = 0.2, n = 1;
        };
        std::map<std::tuple<int, std::string, int>, std::vector<Glow>> by; // part, kind, looking: 1 ahead, -1 back, 0 aside
        static constexpr const char* kKinds[] = {"brake_", "low_beam_", "high_beam_", "left_blinker_", "right_blinker_", "reverse_"};
        for (const auto& [name, s] : mod.lights.s) {
            const V3 p = place(s);
            const int part = mod.part_of(s, p.y);
            if (name.starts_with("interior_light_")) rooms[part] += "\n[interiorlight]\npb_salon\n" + num((std::clamp)(value(s, "range", 4), 1.0, 8.0) * 0.7) + "\n255\n248\n230\n" + three(put(p, part));
            for (const auto* k : kKinds) {
                if (!name.starts_with(k) || digits(name, std::string_view(k).size()) < 1) continue;
                const double y = put(p, part).y;
                const int looks = std::fabs(value(s, "roty")) > 75 && std::fabs(value(s, "roty")) < 105 ? 0 : y > 0 ? 1 : -1;
                auto& v = by[{part, k, looks}];
                const double size = (std::clamp)(value(s, "scalex", 0.25), 0.05, 0.6);
                bool joined_one = false;
                for (auto& g : v) // (rows of little lamps: one glow for those close together)
                    if (!joined_one && std::hypot(g.at.x - p.x, g.at.y - p.y, g.at.z - p.z) < 0.28) {
                        g.at = {(g.at.x * g.n + p.x) / (g.n + 1), (g.at.y * g.n + p.y) / (g.n + 1), (g.at.z * g.n + p.z) / (g.n + 1)};
                        g.n += 1, g.size = (std::max)(g.size, size), joined_one = true;
                    }
                if (!joined_one) v.push_back({p, size, 1});
            }
        }
        for (const auto& [k, v] : by) {
            const auto& [part, kind, looks] = k;
            std::array<int, 3> col{255, 244, 224};
            std::string var = "lights_stand";
            if (kind == "brake_") col = {255, 16, 8}, var = "lights_bremse";
            else if (kind == "high_beam_") var = "lights_fern";
            else if (kind == "left_blinker_") col = {255, 150, 10}, var = "lights_blinker_l";
            else if (kind == "right_blinker_") col = {255, 150, 10}, var = "lights_blinker_r";
            else if (kind == "reverse_") var = "lights_rueck";
            else if (looks == 0) col = {255, 140, 10};
            else if (looks < 0) col = {255, 16, 8};
            for (const auto& g : v) {
                const V3 p = put(g.at, part);
                const V3 d = looks ? V3{0, static_cast<double>(looks), 0} : V3{p.x < 0 ? -1.0 : 1.0, 0, 0};
                glows[part] += "\n[light_enh_2]\n" + three(p) + three(d) + "0\n0\n1\n0\n0\n" + std::to_string(col[0]) + "\n" + std::to_string(col[1]) + "\n" + std::to_string(col[2]) + "\n" +
                               num(looks ? (std::clamp)(g.size * 1.0, 0.1, 0.35) : 0.07) + "\n220\n250\n" + var + "\n1\n0.1\n1\n1\n0.04\n";
            }
        }
        // the beams on the road: 0 the long ones, 1 the short ones (Spot_Select)
        const double front = hi[0] - mid[0] - 0.05;
        spots_cfg = "\n[spotlight]\n0\n" + num(front) + "\n" + num(0.9 + kSag) + "\n0\n1\n-0.05\n255\n246\n228\n140\n18\n60\n\n[spotlight]\n0\n" + num(front) + "\n" + num(0.9 + kSag) + "\n0\n1\n-0.13\n255\n246\n228\n55\n28\n78\n";
        for (int q = 0; q < mod.parts; ++q)
            if (rooms[q].empty())
                for (const double f : {0.2, 0.5, 0.8}) rooms[q] += "\n[interiorlight]\npb_salon\n2.8\n255\n248\n230\n" + three({0, lo[q] - mid[q] + (hi[q] - lo[q]) * f, top - 0.6 + kSag});
    }
    static std::string three(const V3& p) { return num(p.x) + "\n" + num(p.y) + "\n" + num(p.z) + "\n"; }

    // ---- people: where they walk, sit and stand ----
    std::vector<int> ins, outs; // doors, in the order of the entries and exits
    void people(int part, std::vector<std::pair<int, bool>>& order, std::string& paths, std::string& cabin) {
        std::vector<V3> at;
        std::set<std::pair<int, int>> ties;
        const auto node = [&](const V3& p) {
            for (std::size_t i = 0; i < at.size(); ++i)
                if (std::hypot(at[i].x - p.x, at[i].y - p.y) < 0.25 && std::fabs(at[i].z - p.z) < 0.3) return static_cast<int>(i);
            at.push_back(p);
            return static_cast<int>(at.size()) - 1;
        };
        const auto tie = [&](int a, int b) {
            if (a != b) ties.insert({(std::min)(a, b), (std::max)(a, b)});
        };
        double floor = 1e9;
        for (const auto& s : spots)
            if (s.part == part) floor = (std::min)(floor, s.sits ? s.at.z - 0.4 : s.at.z - 0.02);
        if (floor > 5) floor = 0.9;
        floor = (std::clamp)(floor, 0.2, 1.8);
        const double w = wide / 2;
        std::map<int, std::array<int, 2>> ends; // door -> its entry, its exit
        for (const auto& d : mod.doors) {
            if (d.part != part) continue;
            auto& e = ends[d.first];
            e = {-1, -1};
            const double s = d.side == 'r' ? 1 : -1;
            std::map<char, std::vector<Mark>> ways;
            for (const auto& k : marks)
                if (k.side == d.side && k.door == d.no) ways[k.way].push_back(k);
            for (auto& [way, v] : ways) {
                const bool in = way < 'n';
                std::sort(v.begin(), v.end(), [](const Mark& a, const Mark& b) { return a.no < b.no; });
                std::erase_if(v, [&](const Mark& k) { return k.at.x * s > w + 0.45 || (mod.joined && mod.part_of(k.at.y) != part); }); // (the street, and the other half)
                if (v.empty()) continue;
                int last = -1;
                for (const auto& k : v) {
                    const int i = node({k.at.x, k.at.y, (std::max)(k.at.z, 0.2)});
                    if (last >= 0) tie(last, i);
                    last = i;
                }
                // (one way of each door ends outside it)
                const V3& o = in ? v.front().at : v.back().at;
                int& end = e[in ? 0 : 1];
                if (end >= 0 || std::hypot(o.x - s * w, o.y - d.at.y) > 1.8) continue;
                end = node({s * (w + 0.12), d.at.y ? d.at.y : o.y, (std::max)(o.z, 0.2)});
                tie(end, node({o.x, o.y, (std::max)(o.z, 0.2)}));
            }
        }
        if (at.empty()) { // no ways of its own: one down the middle
            std::vector<double> y{hi[part] - 2.2, lo[part] + 0.8};
            for (const auto& d : mod.doors)
                if (d.part == part && d.at.y > y[1] && d.at.y < y[0]) y.push_back(d.at.y);
            std::sort(y.rbegin(), y.rend());
            int last = -1;
            for (const double q : y) {
                const int i = node({0, q, floor});
                if (last >= 0) tie(last, i);
                last = i;
            }
        }
        const auto nearest = [&](const V3& p, int but) {
            int b = -1;
            double least = 1e9;
            for (std::size_t i = 0; i < at.size(); ++i)
                if (const double l = std::hypot(at[i].x - p.x, at[i].y - p.y, (at[i].z - p.z) * 2); static_cast<int>(i) != but && std::fabs(at[i].x) < w - 0.05 && l < least) least = l, b = static_cast<int>(i);
            return b;
        };
        for (const auto& d : mod.doors) {
            if (d.part != part) continue;
            auto& e = ends[d.first];
            const double s = d.side == 'r' ? 1 : -1;
            for (const int q : {0, 1})
                if (e[static_cast<std::size_t>(q)] < 0 && (q ? d.out : d.in)) {
                    const V3 p{s * (w + 0.12), d.at.y, floor};
                    const int i = nearest(p, -1);
                    at.push_back(p);
                    e[static_cast<std::size_t>(q)] = static_cast<int>(at.size()) - 1;
                    if (i >= 0) tie(i, static_cast<int>(at.size()) - 1);
                }
        }
        // one net: what hangs loose is tied to the nearest of the rest
        std::vector<int> of(at.size());
        const std::function<int(int)> root = [&](int i) { return of[static_cast<std::size_t>(i)] == i ? i : of[static_cast<std::size_t>(i)] = root(of[static_cast<std::size_t>(i)]); };
        std::iota(of.begin(), of.end(), 0);
        for (const auto& [a, b] : ties) of[static_cast<std::size_t>(root(a))] = root(b);
        for (;;) {
            double least = 1e9;
            std::pair<int, int> best{-1, -1};
            for (std::size_t i = 0; i < at.size(); ++i)
                for (std::size_t j = i + 1; j < at.size(); ++j)
                    if (root(static_cast<int>(i)) != root(static_cast<int>(j)))
                        if (const double l = std::hypot(at[i].x - at[j].x, at[i].y - at[j].y, (at[i].z - at[j].z) * 2); l < least) least = l, best = {static_cast<int>(i), static_cast<int>(j)};
            if (best.first < 0) break;
            tie(best.first, best.second);
            of[static_cast<std::size_t>(root(best.first))] = root(best.second);
        }
        int back = 0, ahead = 0;
        for (std::size_t i = 1; i < at.size(); ++i) {
            if (std::fabs(at[i].x) < w - 0.3 && at[i].y > at[static_cast<std::size_t>(ahead)].y) ahead = static_cast<int>(i);
            if (std::fabs(at[i].x) < w - 0.3 && at[i].y < at[static_cast<std::size_t>(back)].y) back = static_cast<int>(i);
        }
        paths = "Feditor\n\n";
        for (const auto& p : at) {
            const V3 q = put(p, part);
            paths += block("pathpnt", q.x, q.y, q.z);
        }
        for (const auto& [a, b] : ties) paths += block("next_stepsound", 0) + block("next_roomheight", 2.0) + block("pathlink", a, b);
        cabin = "Feditor\n\n";
        int sale_door = -1; // (the way in beside whoever drives is the one where tickets are sold)
        if (sells && part == 0) {
            double least = 4;
            for (const auto& [d, e] : ends)
                if (e[0] >= 0 && mod.doors[static_cast<std::size_t>(d)].in)
                    if (const double l = std::fabs(at[static_cast<std::size_t>(e[0])].y - sale.y); l < least) least = l, sale_door = d;
        }
        if (part && !mod.truck) cabin += block("linkToPrevVeh", ahead);
        if (part + 1 < mod.parts && !mod.truck) cabin += block("linkToNextVeh", back);
        for (const int q : {0, 1})
            for (const auto& [d, e] : ends)
                if (const int i = e[static_cast<std::size_t>(q)]; i >= 0 && (q ? mod.doors[static_cast<std::size_t>(d)].out : mod.doors[static_cast<std::size_t>(d)].in)) {
                    cabin += block(q ? "exit" : "entry", i);
                    if (!q && d != sale_door) cabin += "{noticketsale}\n\n";
                    order.push_back({d, q == 1});
                }
        if (!part)
            if (const auto* h = section(mod.ini, "posdriverhead")) {
                const V3 p = put(place(*h), 0);
                cabin += block("drivpos", p.x, p.y - 0.05, p.z - 0.68, 0.47, 0);
            }
        if (sale_door >= 0)
            if (const int i = nearest({sale.x + (sale.x < 0 ? 0.35 : -0.35), sale.y, floor}, -1); i >= 0) {
                const V3 p = put(sale, 0);
                cabin += block("ticket_sale", i, p.x, p.y, p.z + 0.06) + block("ticket_sale_money_point", p.x, p.y + 0.05, p.z + 0.05, 0.06, 0.03) + block("ticket_sale_change_point", p.x, p.y - 0.08, p.z + 0.02, 0.04, 0.03);
            }
        if (const auto* g = section(mod.ini, "pathturnstile1_1"); g && value(*g, "enabled", 1) > 0.5 && mod.part_of(place(*g).y) == part) { // the turnstile: whoever has a ticket puts it in
            const V3 o = place(*g);
            if (const int i = nearest({o.x, o.y, floor}, -1); i >= 0) {
                const V3 p = put({o.x + 0.3, o.y, floor + 1.05}, part);
                cabin += block("stamper", i, p.x, p.y, p.z);
            }
        }
        for (const auto& s : spots)
            if (s.part == part) {
                const V3 p = put(s.at, part);
                cabin += block("passpos", p.x, p.y, s.sits ? p.z - 0.42 : p.z - 0.02, s.sits ? 0.42 : 0.0, s.yaw);
            }
    }

    // ---- texts ----
    std::string doors_script(const std::vector<std::pair<int, bool>>& order) {
        std::string o, q, ia;
        std::string open = "0", wants = "0";
        const bool right = std::any_of(mod.doors.begin(), mod.doors.end(), [](const Door& d) { return d.side == 'r'; });
        for (const auto& d : mod.doors) {
            const std::string k = std::to_string(d.first), a = "pb_abre_" + k, x = "pb_x" + k;
            o += "{trigger:" + trigger_of(d) + "}\n\t(L.L." + a + ") 0.5 > (L.L.pb_v) 5 > ||\n\t{if}\n\t\t0 (S.L." + a + ")\n\t{else}\n\t\t1 (S.L." + a + ")\n\t{endif}\n{end}\n\n";
            q += "\t(L.L." + a + ") (L.L.pb_era_" + k + ") = !\n\t{if}\n\t\t(L.L." + a + ") (S.L.pb_era_" + k + ")\n\t\t(L.L." + a + ")\n\t\t{if}\n\t\t\t(T.L.ev_pb_abre_" + k + ")\n\t\t{else}\n\t\t\t(T.L.ev_pb_cierra_" + k + ")\n\t\t{endif}\n\t{endif}\n";
            q += "\t(L.L." + a + ")\n\t{if}\n\t\t1 (L.L." + x + ") (L.L.pb_dt) " + num(1 / d.opens) + " * + min (S.L." + x + ")\n\t{else}\n\t\t0 (L.L." + x + ") (L.L.pb_dt) " + num(1 / d.shuts) + " * - max (S.L." + x + ")\n\t{endif}\n";
            q += "\t(L.L." + x + ") (L.L." + x + ") * 3 2 (L.L." + x + ") * - * (S.L.door_" + k + ")\n";
            open += " (L.L." + a + ") || (L.L." + x + ") 0.03 > ||";
            ia += "\t(L.L.pb_i) " + std::string(d.side == 'r' || !right ? "" : "0 * ") + "(S.L." + a + ")\n";
            for (const char* v : {"pb_abre_", "pb_era_", "pb_x", "door_"}) vars.insert(v + k);
        }
        // every door of a side with one key
        o += "{trigger:bus_doorfront5}\n\t0";
        for (const auto& d : mod.doors)
            if (d.side == 'r' || !right) o += " (L.L.pb_abre_" + std::to_string(d.first) + ") ||";
        o += " (L.L.pb_v) 5 > || 1 - abs (S.L.pb_i)\n";
        for (const auto& d : mod.doors)
            if (d.side == 'r' || !right) o += "\t(L.L.pb_i) (S.L.pb_abre_" + std::to_string(d.first) + ")\n";
        o += "{end}\n\n";
        q += "\t" + open + " (S.L.pb_abiertas)\n";
        int n[2]{};
        for (const auto& [d, out] : order) {
            const std::string e = std::string(out ? "PAX_Exit" : "PAX_Entry") + std::to_string(n[out ? 1 : 0]++);
            q += "\t(L.L.pb_x" + std::to_string(d) + ") 0.9 > (S.L." + e + "_Open)\n";
            vars.insert(e + "_Open"), vars.insert(e + "_Req");
            if (out) wants += " (L.L." + e + "_Req) (L.L." + e + "_Open) 0.5 < && ||";
        }
        q += "\t" + wants + " (L.L.haltewunsch) 0.5 < && (L.L.elec_busbar_main) &&\n\t{if}\n\t\t1 (S.L.haltewunsch)\n\t\t(T.L.ev_pb_timbre)\n\t{endif}\n\t(L.L.pb_abiertas)\n\t{if}\n\t\t0 (S.L.haltewunsch)\n\t{endif}\n";
        return o + "{macro:pb_ia_puertas}\n\t(L.L.AI_Scheduled_AtStation) 0.5 > (L.L.pb_v) 1 < && (S.L.pb_i)\n" + ia + "{end}\n\n{macro:pb_puertas}\n" + q + "{end}\n\n" + toggles;
    }
    void script(const std::vector<std::pair<int, bool>>& order) {
        std::string s = kScript, wheels;
        for (std::size_t i = 0; i < (std::min<std::size_t>)(4, mod.axles.size()); ++i)
            for (const char* q : {"L", "R"}) wheels += "\t(L.L.pb_f) (S.L.Axle_Brakeforce_" + std::to_string(i) + "_" + q + ")\n";
        const auto swap = [&](const char* what, const std::string& by) {
            if (const auto at = s.find(what); at != std::string::npos) s.replace(at, std::string_view(what).size(), by);
        };
        swap("@RUEDAS@", wheels);
        swap("@PUERTAS@", doors_script(order));
        std::string shifts = "{trigger:kw_s_R_fest}\n\t-1 (S.L.pb_pide)\n\t(M.L.pb_cambia)\n{end}\n\n{trigger:kw_s_N_fest}\n\t0 (S.L.pb_pide)\n\t(M.L.pb_cambia)\n{end}\n\n", sale_keys;
        for (int g = 1; g <= 8; ++g) shifts += "{trigger:kw_s_" + std::to_string(g) + "_fest}\n\t" + std::to_string(g) + " (S.L.pb_pide)\n\t(M.L.pb_cambia)\n{end}\n\n";
        for (int k = 0; sells && k < 6; ++k)
            sale_keys += "{trigger:pb_boleto_" + std::to_string(k + 1) + "}\n\t(L.L.elec_busbar_main)\n\t{if}\n\t\t" + std::to_string(k) + " (S.L.GivenTicket)\n\t\t(T.L.ev_pb_boleto)\n\t{endif}\n{end}\n\n{trigger:pb_vuelto_" + std::to_string(k + 1) + "}\n\t" +
                         std::to_string(k) + " (M.V.GiveChangeCoin)\n\t(T.L.ev_pb_moneda)\n{end}\n\n";
        swap("@CAMBIOS@", shifts);
        swap("@BOLETOS@", sale_keys);
        std::string list = kVars;
        std::replace(list.begin(), list.end(), ' ', '\n');
        for (const auto& v : vars) list += "\n" + v;
        const auto& e = mod.engine;
        const auto get = [&](const char* sec, const char* k, double other, double a, double b) { return (std::clamp)(real(e.get(sec, k), other), a, b); };
        const double idle = get("engine", "idle_rpm", 700, 300, 1500), most = (std::max)(get("engine", "max_rpm", 2600, 1000, 12000), idle * 1.6);
        const double peak = (std::clamp)(get("engine", "peak_rpm", 1300, 500, 11000), idle * 1.05, most * 0.9);
        const double par = get("engine", "peak_rpm_torque", 1100, 50, 6000), low = (std::clamp)(get("engine", "idle_rpm_torque", par * 0.5, 0, 6000), par * 0.35, par);
        const char* box = mod.manual ? "manual_gearbox" : "automatic_gearbox";
        const int gears = static_cast<int>(get(box, "num_forward_ratios", 5, 1, 12));
        std::string rel = "\n[newcurve]\npb_rel\n\n[pnt]\n-1\n" + num(-std::fabs(get(box, "reverse_ratio", 4, -20, 20))) + "\n\n[pnt]\n0\n0\n";
        double r = 3.5;
        for (int g = 1; g <= gears; ++g) r = get(box, ("fwd_ratio_" + std::to_string(g)).c_str(), r * 0.68, 0.2, 20), rel += "\n[pnt]\n" + std::to_string(g) + "\n" + num(r) + "\n";
        double mass = 0;
        for (int q = 0; q < mod.parts; ++q) mass += weight(q);
        const auto con = [](const char* n, double v) { return "[const]\n" + std::string(n) + "\n" + num(v) + "\n\n"; };
        std::string c = "Feditor\n\n" + con("pb_ralenti", idle) + con("pb_max", most) + con("pb_calado", idle + (most - idle) * 0.45) + con("pb_par_max", par) + con("pb_conv", mod.manual ? 0.3 : 0.9) + con("pb_marchas", gears) +
                        con("pb_puente", get("differential", "gearratio", 6, 1, 20)) + con("pb_freno", mass * 1000 * 6) + con("pb_mano", mass * 1000 * 4) + con("pb_ruedas", 2.0 * static_cast<double>((std::min<std::size_t>)(4, mod.axles.size()))) +
                        con("pb_giro", (std::clamp)(real(mod.lights.get("lights_settings", "blinking_speed"), 0.8), 0.3, 2.0)) + con("pb_vel_max", (std::max)(20.0, value_of("speed", "maxvalue", 130))) +
                        con("pb_rpm_max", (std::max)(1000.0, value_of("rpm", "maxvalue", 2600))) + con("pb_cuadros", (std::max)(1, frames)) + con("pb_cuadros2", (std::max)(1, frames2)) + con("pb_manual", mod.manual ? 1 : 0);
        c += "[newcurve]\npb_par\n\n[pnt]\n0\n0\n\n[pnt]\n" + num(idle * 0.6) + "\n" + num(low * 0.7) + "\n\n[pnt]\n" + num(idle) + "\n" + num(low) + "\n\n[pnt]\n" + num(peak) + "\n" + num(par) + "\n\n[pnt]\n" + num(peak + (most - peak) * 0.7) + "\n" + num(par * 0.8) + "\n\n[pnt]\n" + num(most) + "\n" +
             num(par * 0.35) + "\n" + rel;
        if (!write_text(dir / "Script" / "pb_bus.osc", "'\tBus brought from Proton Bus by Feditor: a plain script of Feditor's own\n" + s) || !write_text(dir / "Script" / "pb_variables.txt", list + "\n") ||
            !write_text(dir / "Script" / "pb_textos.txt", "pb_cartel\nSetLineTo\npb_pantalla\n") || !write_text(dir / "Script" / "pb_constantes.txt", c))
            no_write();
    }
    double weight(int part) const { // tonnes
        const double v = real(mod.ini.get("data", ("mass" + std::to_string(part + 1)).c_str()), part ? 7500 : 11500) / 1000;
        return (std::clamp)(v, 2.0, 45.0);
    }

    // Each part's origin, which is where OMSI has its weight: where the mod puts it, and always held up by its axles (behind them
    // all it tips over and hops).
    void balance() {
        for (const int q : {0, 1, 2}) {
            mid[q] = hi[q] > lo[q] ? (lo[q] + hi[q]) / 2 : 0;
            if (q >= mod.parts) continue;
            double first = -1e9, last = 1e9;
            int n = 0;
            for (const auto& a : mod.axles)
                if (a.part == q) first = (std::max)(first, a.y), last = (std::min)(last, a.y), ++n;
            if (!n) continue;
            if (const auto* g = section(mod.ini, "poscenterofmass" + std::to_string(q + 1)); g && g->count("posz")) mid[q] = value(*g, "posz");
            if (first - last > 0.5) mid[q] = (std::clamp)(mid[q], last + 0.2 * (first - last), first - 0.2 * (first - last));
            else if (q) mid[q] = (std::clamp)(mid[q], last, last + 0.35 * (std::max)(0.0, mod.joint[q - 1] - last)); // (one axle: the rest hangs on the joint)
        }
    }
    // What each of a part's axles carries (kN), as the game shares it out.
    std::vector<double> loads(int part, const std::vector<const Axle*>& ax) const {
        const double w = weight(part) * 9.81, n = static_cast<double>((std::max<std::size_t>)(1, ax.size()));
        double sy = 0, syy = 0;
        for (const auto* a : ax) sy += a->y - mid[part], syy += (a->y - mid[part]) * (a->y - mid[part]);
        std::vector<double> o(ax.size(), w / n);
        const double det = n * syy - sy * sy;
        if (ax.size() == 1 && part) {
            const double y = ax[0]->y, arm = mod.joint[part - 1] - y;
            if (arm > 0.5) o[0] = w * (1 - (std::clamp)((mid[part] - y) / arm, 0.0, 0.5));
        } else if (det > 1e-6)
            for (std::size_t i = 0; i < ax.size(); ++i) o[i] = (std::max)(w / n * 0.2, w * (syy - sy * (ax[i]->y - mid[part])) / det);
        return o;
    }

    void sound() {
        std::string o = "Feditor\n\n";
        int n = 0, odd = 0;
        std::vector<std::string> lost; // (those it names and does not bring)
        std::map<std::string, std::pair<std::string, int>> had; // where from: its name here and its rate
        std::set<std::string> copied;
        const auto take = [&](const std::string& f, int& rate) -> std::string {
            const auto p = mod.file(f);
            const auto [it, fresh] = had.try_emplace(lower(path_utf8(p)));
            auto& [nm, hz] = it->second;
            if (fresh) {
                if (p.empty() || !is_file(p)) return lost.push_back(f.substr(f.find_last_of("/\\") + 1)), std::string();
                const auto stem = file_stem(clean_name(path_utf8(p.stem())), 40);
                std::string as = stem + ".wav";
                for (int k = 2; !copied.insert(lower(as)).second; ++k) as = stem + "_" + std::to_string(k) + ".wav"; // (two folders may have one of the same name)
                std::error_code ec;
                fs::create_directories(dir / "Sound", ec);
                if (plain_wav(p, &hz)) {
                    if (!fs::copy_file(p, dir / "Sound" / as, fs::copy_options::overwrite_existing, ec)) no_write();
                } else if (!to_wav(p, dir / "Sound" / as, &hz)) return ++odd, std::string();
                nm = as;
            }
            if (!nm.empty()) rate = hz;
            return nm;
        };
        V3 ear{-0.7, hi[0] - 1.1, 1.9};
        if (const auto* h = section(mod.ini, "posdriverhead")) ear = place(*h);
        // Who hears it, and from how far: [3d] ends with how near it is heard in full, and beyond it fades as 1/distance. Proton fades from
        // a metre on but keeps part of it everywhere (spatialBlend): as loud at the wheel as there, and never less than OMSI's own buses have.
        const auto where = [&](const Section& s, double least) {
            const auto* e = section(mod.sounds, "engine_location");
            const V3 p = value(s, "useposengine") > 0.5 && e ? place(*e) : s.count("posx") || s.count("posz") ? place(s) : ear;
            const double d = std::hypot(p.x - ear.x, p.y - ear.y, p.z - ear.z), near_ = (std::max)(1.0, value(s, "mindist", 1)), blend = (std::clamp)(value(s, "spatialblend", 1), 0.0, 1.0);
            const double there = 1 - blend + blend * (std::min)(1.0, near_ / (std::max)(0.1, d));
            const auto who = s.find("whentoplay");
            const auto w = who == s.end() ? std::string() : lower(who->second);
            return std::string(w.starts_with("external") ? "[viewpoint]\n5\n\n" : w.starts_with("internal") || w.starts_with("driver") || w.starts_with("passenger") ? "[viewpoint]\n2\n\n" : "") + "[3d]\n" + three(put(p, 0)) +
                   num((std::clamp)(there * d, least, 12.0)) + "\n\n";
        };
        const auto loop = [&](const std::string& nm, int rate, const char* var, double ref, double vol) {
            return "[loopsound]\n" + nm + "\n" + std::to_string(rate) + "\n" + var + "\n" + num(ref) + "\n" + num((std::clamp)(vol, 0.05, 1.5)) + "\n\n";
        };
        const auto curve = [](const char* var, std::initializer_list<std::pair<double, double>> q) {
            std::string c = std::string("[volcurve]\n") + var + "\n";
            for (const auto& [x, y] : q) c += "[pnt]\n" + num(x) + "\n" + num(y) + "\n";
            return c + "\n";
        };
        const double most = (std::max)(1000.0, real(mod.sounds.get("sound_manager", "max_rpm"), real(mod.engine.get("engine", "max_rpm"), 2600)));
        for (const auto& [name, s] : mod.sounds.s) {
            int rate = 44100;
            if (name.starts_with("sound") && digits(name, 5) > 0) {
                const bool slows = value(s, "is_retarder") > 0.5, turbo = value(s, "is_turbo") > 0.5;
                const auto it = s.find("file");
                const auto nm = it == s.end() ? std::string() : take(it->second, rate);
                if (nm.empty()) continue;
                if (value(s, "is_transmission") > 0.5) { // it goes with the speed
                    const double top_ = (std::clamp)(value(s, "transmissionmaxpitch", 1.1), 0.3, 3.0), low = (std::clamp)(value(s, "transmissionminpitch", 0.2) / top_, 0.1, 0.8) * 70;
                    o += loop(nm, rate, "pb_v", 70 / top_, value(s, "volumemultiplier", 1)) + where(s, 5) +
                         curve("pb_v", {{low * 0.5, 0}, {low, (std::clamp)(value(s, "transmissionminvolume", 0.1), 0.0, 1.5)}, {70, (std::clamp)(value(s, "transmissionmaxvolume", 0.2), 0.0, 1.5)}});
                    ++n;
                    continue;
                }
                std::vector<std::pair<double, double>> v, p;
                for (int i = 1; i <= 8; ++i) {
                    const auto x = "x", y = "y";
                    for (auto& [c, to] : {std::pair{"v", &v}, std::pair{"p", &p}}) {
                        const std::string k = c + std::to_string(i);
                        if (s.count(k + x) && s.count(k + y)) to->push_back({real(s.at(k + x)), real(s.at(k + y))});
                    }
                }
                std::sort(v.begin(), v.end()), std::sort(p.begin(), p.end());
                // one straight line of pitch is all OMSI has: right where it is loudest
                double at = 0.5, loud = -1, pitch = 1;
                for (const auto& [x, y] : v)
                    if (y > loud) loud = y, at = x;
                at = (std::clamp)(at, (std::clamp)(real(mod.engine.get("engine", "idle_rpm"), 700) / most, 0.05, 0.6), 1.0);
                if (!p.empty()) {
                    pitch = p.back().second;
                    for (std::size_t i = 0; i < p.size(); ++i)
                        if (at <= p[i].first) {
                            pitch = i ? p[i - 1].second + (p[i].second - p[i - 1].second) * (at - p[i - 1].first) / (std::max)(1e-6, p[i].first - p[i - 1].first) : p[i].second;
                            break;
                        }
                }
                pitch = (std::clamp)(pitch * value(s, "pitchmultiplier", 1), 0.2, 4.0);
                o += "[loopsound]\n" + nm + "\n" + std::to_string(rate) + "\nengine_n\n" + num(at * most / pitch) + "\n" + num((std::clamp)(value(s, "volumemultiplier", 1), 0.05, 1.5)) + "\n\n" + where(s, 5) + "[volcurve]\nengine_n\n[pnt]\n120\n0\n";
                if (v.empty()) v = {{0, 1}, {1, 1}};
                double before = 120;
                for (const auto& [x, y] : v) before = (std::max)(before + 1, x * most), o += "[pnt]\n" + num(before) + "\n" + num((std::clamp)(y, 0.0, 1.5)) + "\n";
                o += "\n";
                if (slows) o += curve("pb_carga", {{0, 1}, {0.05, 0}}) + curve("pb_v", {{3, 0}, {10, 1}}); // (the foot off, and rolling)
                if (value(s, "playonlywhenaccelerating") > 0.5 || turbo) o += "[volcurve]\npb_carga\n[pnt]\n0\n0\n[pnt]\n0.3\n1\n\n";
                ++n;
                continue;
            }
            if (name == "airconditioningslow" || name == "airconditioningfast") {
                const auto it = s.find("file");
                if (const auto nm = it == s.end() ? std::string() : take(it->second, rate); !nm.empty())
                    o += "[loopsound]\n" + nm + "\n" + std::to_string(rate) + "\npb_uno\n1\n" + num((std::clamp)(value(s, "volume", 0.5), 0.05, 1.5)) + "\n\n" + where(s, 3) + "[volcurve]\n" + (name.ends_with("slow") ? "pb_aire_s1" : "pb_aire_s2") + "\n[pnt]\n0\n0\n[pnt]\n1\n1\n\n", ++n;
                continue;
            }
            if (name == "reverse" || name == "hasopendoor" || name == "brakingwheels" || name == "noiseextra") { // as long as it lasts
                const auto it = s.find("file");
                if (const auto nm = it == s.end() ? std::string() : take(it->second, rate); !nm.empty())
                    o += loop(nm, rate, "pb_uno", 1, value(s, "volume", 1)) + where(s, name == "noiseextra" ? 5 : 3) +
                         (name == "reverse" ? curve("lights_rueck", {{0, 0}, {1, 1}}) : name == "hasopendoor" ? curve("pb_abiertas", {{0, 0}, {1, 1}}) : name == "noiseextra" ? curve("pb_v", {{3, 0}, {50, 1}}) : curve("pb_v", {{2, 0}, {12, 1}}) + curve("Brake", {{0.05, 0}, {0.8, 1}})), ++n;
                continue;
            }
            std::string ev;
            static constexpr std::pair<const char*, const char*> kOnce[] = {{"turnelectricon", "ev_pb_corriente_si"}, {"turnelectricoff", "ev_pb_corriente_no"}, {"genericbuttonon", "ev_pb_boton_si"}, {"genericbuttonoff", "ev_pb_boton_no"},
                                                                           {"beamsbutton", "ev_pb_luz"}, {"brakepedal", "ev_pb_freno"}, {"wiper1start", "ev_pb_limpia_va"}, {"wiper1end", "ev_pb_limpia_vuelve"},
                                                                           {"turnengineon", "ev_pb_prende"}, {"turnengineoff", "ev_pb_apaga"}, {"horn", "ev_pb_bocina"}, {"blinkers", "ev_pb_giro"},
                                                                           {"stoprequest", "ev_pb_timbre"}, {"parkingbrakeon", "ev_pb_mano_pone"}, {"parkingbrakeoff", "ev_pb_mano_suelta"}, {"gearbutton", "ev_pb_cambio"}, {"ticketmachine", "ev_pb_boleto"}, {"genericbeep", "ev_pb_moneda"}};
            for (const auto& [k, e] : kOnce)
                if (name == k) ev = e;
            for (const char side : {'r', 'l'})
                if (const std::string k = side == 'r' ? "rightdoor" : "leftdoor"; name.starts_with(k))
                    if (const auto* d = door(side, digits(name, k.size()))) ev = (name.ends_with("open") ? "ev_pb_abre_" : name.ends_with("close") ? "ev_pb_cierra_" : "") + (name.ends_with("open") || name.ends_with("close") ? std::to_string(d->first) : std::string());
            if (ev.empty()) continue;
            const auto it = s.find("file");
            if (const auto nm = it == s.end() ? std::string() : take(it->second, rate); !nm.empty())
                o += "[sound]\n" + nm + "\n" + num((std::clamp)(value(s, "volume", 1), 0.05, 1.5)) + "\n\n" + where(s, 3) + "[trigger]\n" + ev + "\n\n", ++n;
        }
        if (odd) note(fmt("%d sonidos no son .wav comunes y no se llevaron.", odd));
        if (!lost.empty()) {
            std::string names;
            for (std::size_t i = 0; i < lost.size() && i < 40; ++i) names += (i ? ", " : "") + lost[i];
            note(fmt("El bus nombra %d sonidos que no trae, y no van a sonar:", static_cast<int>(lost.size())) + " " + names + (lost.size() > 40 ? "…" : ""));
        }
        if (n && !write_text(dir / "Sound" / "pb_sonidos.cfg", o)) no_write();
        has_sound = n > 0;
    }
    bool has_sound = false;

    static std::string stem_of(int part) { return part == 0 ? "pb_bus" : part == 1 ? "pb_atras" : "pb_atras2"; }
    static std::string tail_of(int part) { return part == 0 ? ".bus" : part == 1 ? "_atras.bus" : "_atras2.bus"; }
    V3 joint_at(int k, int part) const { // the joint between parts k and k + 1
        const auto* j = section(mod.ini, k ? "posjoint2" : "posjoint1");
        return put({0, mod.joint[k], j ? value(*j, "posy", 0.45) : mod.truck ? 1.1 : 0.45}, part);
    }
    std::string card(int part, const std::string& stem) { // the .bus
        const std::string model = stem_of(part);
        std::string s = "Brought from Proton Bus by Feditor. The model belongs to its author: ask them before publishing it.\n\n";
        if (!part) s += block("friendlyname", "Proton Bus", clean_name(mod.name), "");
        s += part ? "[scriptshare]\n\n" : has_sound ? block("sound", "Sound\\pb_sonidos.cfg") : std::string();
        s += block("model", "Model\\" + model + ".cfg") + block("paths", "Model\\" + model + "_pasos.cfg") + block("passengercabin", "Model\\" + model + "_gente.cfg") + block("varnamelist", 1, "Script\\pb_variables.txt") +
             block("stringvarnamelist", 1, "Script\\pb_textos.txt") + (part ? std::string() : block("script", 1, "Script\\pb_bus.osc") + block("constfile", 1, "Script\\pb_constantes.txt"));
        const double m = weight(part), L = (std::max)(3.0, hi[part] - lo[part]), middle = (hi[part] + lo[part]) / 2 - mid[part];
        std::vector<const Axle*> ax;
        for (const auto& a : mod.axles)
            if (a.part == part) ax.push_back(&a);
        const auto* g = section(mod.ini, "poscenterofmass" + std::to_string(part + 1));
        s += block("mass", m) + block("momentofintertia", m * L * L / 12, m * L * L / 12, m * 1.9) + block("boundingbox", wide, L, top - 0.3, 0, middle, 0.3 + (top - 0.3) / 2 + kSag) +
             block("schwerpunkt", (std::clamp)(g ? value(*g, "posy", 0.8) : 0.8, 0.5, 1.4)) + block("rollwiderstand", m * 90);
        // it turns about the axles that do not steer
        double pivot = 0, fixed = 0;
        for (const auto* a : ax)
            if (!a->steers) pivot += a->y - mid[part], fixed += 1;
        pivot = fixed ? pivot / fixed : ax.empty() ? 0 : ax.back()->y - mid[part];
        const double base = part || ax.empty() ? 6 : (std::max)(2.0, ax.front()->y - mid[0] - pivot);
        const double lock = (std::clamp)(real(mod.engine.get("steering", "max_steer_angle"), 35), 15.0, 60.0) * kPi / 180;
        s += block("rot_pnt_long", pivot) + block("inv_min_turnradius", (std::clamp)(std::tan(lock) / base, 0.07, 0.2)) + block("ai_deltaheight", -kSag);
        if (part) { // (a bus bends two ways at its joint; a trailer rolls on its plate as well)
            const V3 p = joint_at(part - 1, part);
            s += block("coupling_front", 0, p.y, p.z) + (mod.truck ? block("coupling_front_character", 88, -14, 14, 0) : block("coupling_front_character", 52, -20, 20, 1) + "[couple_front_open_for_sound]\n\n");
        }
        if (part + 1 < mod.parts) {
            const V3 p = joint_at(part, part);
            s += block("coupling_back", 0, p.y, p.z) + block("couple_back", stem + tail_of(part + 1), "false");
        }
        const auto carried = loads(part, ax);
        for (std::size_t i = 0; i < ax.size(); ++i) {
            const auto* a = ax[i];
            const double load = carried[i], spring = load / 2 / kSag; // kN, kN/m: all of them give the same, and it stands level
            s += block("newachse", "achse_long", a->y - mid[part], "achse_maxwidth", 2 * a->x + 0.3, "achse_minwidth", 2 * a->x - 0.3, "achse_raddurchmesser", 2 * a->radius, "achse_feder", spring, "achse_maxforce", load * 1.9,
                       "achse_daempfer", 0.6 * std::sqrt(spring * load / 2 / 9.81), "achse_antrieb", a->driven ? 1 : 0);
        }
        if (!part) {
            V3 eye{-0.7, hi[0] - 1.1, 1.9};
            if (const auto* h = section(mod.ini, "posdriverhead")) eye = place(*h);
            const V3 e = put(eye, 0);
            for (const auto& [yaw, pitch] : {std::pair{0, -5}, {-50, -4}, {50, -6}, {180, -6}, {0, -35}}) s += block("add_camera_driver", e.x, e.y, e.z, 0, 58, yaw, pitch);
        }
        V3 seat{0, (hi[part] + lo[part]) / 2, top - 0.9};
        if (const auto* h = section(mod.ini, "pospassengercam1"); h && mod.part_of(place(*h).y) == part) seat = place(*h);
        const V3 q = put(seat, part);
        s += block("add_camera_pax", q.x, q.y, q.z, 0, 62, 0, -6) + block("add_camera_pax", q.x, q.y, q.z, 0, 62, 180, -6) + block("set_camera_std", 0) + block("set_camera_outside_center", 0, 0, 1.6);
        if (!part && mirrors) {
            const std::tuple<const char*, V3, int> views[] = {{"leftmirror", {-1.4, hi[0] - 0.5, 2.2}, 171}, {"rightmirror", {1.4, hi[0] - 0.5, 2.2}, 189}, {"middlemirror", {0, hi[0] - 0.8, 2.4}, 180}};
            for (int i = 0; i < plain_mirrors; ++i) {
                const auto& [name, other, yaw] = views[i];
                const auto* h = section(mod.ini, name);
                const V3 p = put(h ? place(*h) : other, 0);
                s += block("add_camera_reflexion", p.x, p.y, p.z, 0, 50, yaw, i == 2 ? -9 : -4);
            }
            if (back_screen) {
                const auto& h = *section(mod.ini, "reversecamera");
                const V3 p = put(place(h), 0);
                s += block("add_camera_reflexion", p.x, p.y, p.z, 0, 70, value(h, "roty", 180), -value(h, "rotx", 15));
            }
        }
        return s;
    }

    void model(int part) {
        const std::string stem = stem_of(part);
        std::string s = "Feditor\n";
        if (!part) {
            if (!schemes.empty()) {
                s += "\n[CTC]\nColorscheme\nTexture\\Pinturas\n0\n";
                for (const int k : skins_used) s += "\n[CTCTexture]\npintura" + std::to_string(k) + "\npb_pintura_" + std::to_string(k) + ".dds\n";
            }
        } else if (!schemes.empty()) {
            s += "\n[CTC]\nColorscheme\nTexture\\Pinturas\n0\n";
            for (const int k : skins_used) s += "\n[CTCTexture]\npintura" + std::to_string(k) + "\npb_pintura_" + std::to_string(k) + ".dds\n";
        }
        if (display || screen) s += "\n[texttexture]\npb_cartel\nFeditor_Cartel\n512\n64\n0\n255\n176\n40\n"
                                    "\n[texttexture]\npb_pantalla\nFeditor_Cartel\n128\n64\n0\n90\n255\n120\n";
        std::string close_, far_;
        int no = 0;
        bool first = true;
        for (const int order : {0, 1, 2}) // (what is seen through after the rest, and the drops over it)
            for (auto& [k, v] : piles) {
                if (std::get<0>(k) != part || std::get<1>(k) != order) continue;
                for (auto& p : v) {
                    if (p.m.triangles.empty()) continue;
                    const std::string file = stem + "_" + std::to_string(++no) + ".o3d";
                    p.m.z_up = true;
                    if (!o3d::write_o3d_file(dir / "Model" / file, p.m)) no_write();
                    std::string b = "\n[mesh]\n" + file + "\n";
                    for (const auto& [t, i] : p.mats) b += "\n[matl]\n" + t + "\n0\n" + p.material;
                    b += p.tail;
                    if (first && p.tail.empty()) b += glows[part] + rooms[part], first = false;
                    close_ += b;
                    if (p.big) far_ += b;
                    p.m = {};
                    p.have.clear();
                }
            }
        if (first) note(tr_lit("Las luces de afuera no se pudieron poner."));
        if (close_.empty()) throw std::runtime_error(tr_lit("Este bus está protegido por su autor o en un formato cerrado, y no se abre."));
        s += "\n[LOD]\n0.07\n" + close_ + "\n[LOD]\n0.005\n" + (far_.empty() ? close_ : far_) + (part ? std::string() : spots_cfg);
        if (!write_text(dir / "Model" / (stem + ".cfg"), s)) no_write();
    }

    std::vector<std::string> schemes;
    void paints() {
        if (skins_used.empty()) return;
        std::string list;
        std::set<int> plain_done;
        int no = 0;
        for (const auto& f : mod.skin_files()) {
            if (pr.cancel) return;
            const auto i = read_ini(f);
            std::string lines;
            ++no;
            for (const int k : skins_used) {
                char key[16];
                std::snprintf(key, sizeof(key), "skin%03d", k);
                const auto from = i.get("skin", key);
                const auto pic = from.empty() ? fs::path() : find(from);
                if (pic.empty()) continue;
                const std::string as = "pintura_" + std::to_string(no) + "_" + std::to_string(k) + ".dds";
                const auto im = load_rgba(pic);
                if (!im.ok()) continue;
                if (!save_dds(dir / "Texture" / "Pinturas" / as, im, false)) no_write();
                if (plain_done.insert(k).second) { // (the first one is what it wears without a choice)
                    std::error_code ec;
                    fs::copy_file(dir / "Texture" / "Pinturas" / as, dir / "Texture" / ("pb_pintura_" + std::to_string(k) + ".dds"), fs::copy_options::overwrite_existing, ec);
                    if (ec) no_write();
                }
                lines += "pintura" + std::to_string(k) + "\n" + as + "\n\n";
            }
            if (lines.empty()) continue;
            const auto nm = clean_name(path_utf8(f.stem()));
            // one item for each texture of a scheme, all with its name
            std::string item;
            std::size_t at = 0;
            while (at < lines.size()) {
                const auto e = lines.find("\n\n", at);
                item += "[item]\n" + nm + "\n" + lines.substr(at, e - at) + "\n\n";
                at = e + 2;
            }
            list += item;
            schemes.push_back(nm);
        }
        for (const int k : skins_used)
            if (!plain_done.count(k)) { // no skin has it: the picture the piece came with
                fs::path own;
                char key[16];
                std::snprintf(key, sizeof(key), "_skin%03d_", k);
                for (const auto& m : meshes)
                    if (own.empty() && has("_" + lower(m.name) + "_", key) && !m.mat.empty() && m.mat[0] >= 0) own = find(mats[static_cast<std::size_t>(m.mat[0])].texture);
                const std::string as = "pb_pintura_" + std::to_string(k) + ".dds";
                if (own.empty()) plain(as, 200, 200, 200);
                else if (convert(own, false, as).file != as) plain(as, 200, 200, 200);
            }
        if (!list.empty() && !write_text(dir / "Texture" / "Pinturas" / "pinturas.cti", list)) no_write();
    }

    void own_pictures() {
        plain("pb_gris.dds", 150, 150, 150);
        plain("pb_cartel.dds", 0, 0, 0);
        Rgba sky; // what its paint mirrors: light above, dark below
        sky.w = sky.h = 64;
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) {
                const double a = y / 63.0;
                const auto v = [&](double up, double down) { return static_cast<std::uint8_t>(a < 0.5 ? up * (1 - 0.35 * a) : down * (1.25 - 0.5 * a)); };
                sky.px.push_back(v(214, 104)), sky.px.push_back(v(226, 106)), sky.px.push_back(v(238, 104)), sky.px.push_back(255);
            }
        if (!save_dds(dir / "Texture" / "pb_cielo.dds", sky, false)) no_write();
        for (int i = 0; i < mirrors; ++i) { // (the game draws over them)
            std::vector<std::uint8_t> b(54 + 64 * 64 * 3, 104);
            std::fill(b.begin(), b.begin() + 54, std::uint8_t{0});
            const auto u32 = [&](std::size_t at, std::uint32_t v) {
                for (std::size_t k = 0; k < 4; ++k) b[at + k] = static_cast<std::uint8_t>(v >> (8 * k));
            };
            b[0] = 'B', b[1] = 'M', b[26] = 1, b[28] = 24;
            u32(2, static_cast<std::uint32_t>(b.size())), u32(10, 54), u32(14, 40), u32(18, 64), u32(22, 64), u32(34, 64 * 64 * 3);
            std::ofstream f(dir / "Texture" / (i ? "reflexion" + std::to_string(i + 1) + ".bmp" : std::string("reflexion.bmp")), std::ios::binary | std::ios::trunc);
            f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
            if (!f) no_write();
        }
        if (display || screen) letters();
    }
    // The destination sign's letters, where OMSI does not have them yet (Feditor's own transport brings the same).
    void letters() {
        const auto at = opt.omsi_root / "Fonts";
        if (is_file(at / "Feditor_Cartel.oft") && is_file(at / "Feditor_Cartel.bmp")) return;
        rg::Image im;
        im.w = 1024, im.h = 512;
        im.bgr.assign(1024 * 512 * 3, 0);
        const rg::Rgb white{255, 255, 255};
        std::string o = "Feditor\n\n[newfont]\nFeditor_Cartel\nFeditor_Cartel.bmp\nFeditor_Cartel.bmp\n60\n3\n\n";
        int x = 2, y = 2;
        for (int c = 33; c < 127; ++c) {
            const std::string s(1, static_cast<char>(c));
            const int w = rg::draw_text(im, s, 0, 0, 200, 46, true, nullptr) + 1;
            if (x + w + 3 > im.w) x = 2, y += 62;
            if (y + 60 > im.h) break;
            (void)rg::draw_text(im, s, x, y + 30, x + w, 46, true, &white);
            o += "[char]\n" + s + "\n" + std::to_string(x) + "\n" + std::to_string(x + w) + "\n" + std::to_string(y) + "\n\n";
            x += w + 3;
        }
        std::vector<std::uint8_t> b(54 + im.bgr.size());
        const auto u32 = [&](std::size_t p, std::uint32_t v) {
            for (std::size_t k = 0; k < 4; ++k) b[p + k] = static_cast<std::uint8_t>(v >> (8 * k));
        };
        b[0] = 'B', b[1] = 'M', b[26] = 1, b[28] = 24;
        u32(2, static_cast<std::uint32_t>(b.size())), u32(10, 54), u32(14, 40), u32(18, 1024), u32(22, 512), u32(34, static_cast<std::uint32_t>(im.bgr.size()));
        for (int r = 0; r < im.h; ++r) std::copy_n(im.bgr.begin() + static_cast<std::ptrdiff_t>(r) * 3072, 3072, b.begin() + 54 + static_cast<std::ptrdiff_t>(im.h - 1 - r) * 3072);
        std::error_code ec;
        fs::create_directories(at, ec);
        std::ofstream f(at / "Feditor_Cartel.bmp", std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
        if (!f || !write_text(at / "Feditor_Cartel.oft", o)) no_write();
    }

    void run() {
        stage("Leyendo el bus…", 0.02f);
        mod.manual = opt.manual;
        if (!mod.read(opt.ini)) throw std::runtime_error(mod.why);
        opt.folder = clean_name(opt.folder);
        if (opt.folder.empty()) throw std::runtime_error(tr_lit("Nombre de la carpeta nueva"));
        dir = opt.omsi_root / "Vehicles" / fs::u8path(opt.folder);
        std::error_code ec;
        if (fs::exists(dir, ec)) throw std::runtime_error(tr_lit("Ya existe una carpeta con ese nombre: elegí otro."));
        // room for it: its pictures weigh more here than as .png
        std::uintmax_t need = 30u << 20;
        for (const auto& d : {mod.pictures, mod.skins})
            for (fs::directory_iterator it(d, ec), end; !ec && it != end; it.increment(ec))
                if (std::error_code e2; it->is_regular_file(e2) && lower(path_utf8(it->path().extension())) == ".png") need += 3u << 20;
        if (const auto sp = fs::space(opt.omsi_root, ec); !ec && sp.available < need) no_write();
        for (const auto& f : mod.models) {
            File3ds d;
            if (!read_3ds(f, d)) throw std::runtime_error(tr_lit("Este bus está protegido por su autor o en un formato cerrado, y no se abre."));
            const int from = static_cast<int>(mats.size());
            for (auto& m : d.mats) mats.push_back(std::move(m));
            for (auto& m : d.meshes) {
                for (int& i : m.mat)
                    if (i >= 0) i += from;
                meshes.push_back(std::move(m));
            }
            pr.frac = pr.frac + 0.15f / static_cast<float>(mod.models.size());
            if (pr.cancel) return;
        }
        // its size, by what is drawn
        double x = 0, z = 0;
        for (const auto& m : meshes) {
            const auto n = "_" + lower(m.name) + "_";
            Mark k;
            if (walk(n, k) || has(n, "_sit_") || has(n, "_stand_") || has(n, "collider") || has(n, "sombra") || has(n, "shadow") || has(n, "_mirror") || has(n, "_articulation")) continue;
            if (has(n, "_wheel_") && !has(n, "_steering_wheel_")) continue; // (the rear part's do not say they are its own: the front one came out twice as long)
            const int part = mod.part_of(n);
            for (const auto& v : m.v) {
                lo[part] = (std::min)(lo[part], v.y), hi[part] = (std::max)(hi[part], v.y), z = (std::max)(z, v.z);
                if (std::fabs(v.x) < 1.33) x = (std::max)(x, std::fabs(v.x)); // (the mirrors stick out)
            }
        }
        if (hi[0] < lo[0]) throw std::runtime_error(tr_lit("Este bus está protegido por su autor o en un formato cerrado, y no se abre."));
        while (mod.parts > 1 && hi[mod.parts - 1] < lo[mod.parts - 1]) --mod.parts; // (nothing is drawn of it)
        mod.joined = mod.parts > 1;
        for (auto& a : mod.axles) a.part = (std::min)(a.part, mod.parts - 1);
        for (auto& d : mod.doors) d.part = (std::min)(d.part, mod.parts - 1);
        balance();
        wide = (std::clamp)(2 * x, 1.6, 2.7), top = (std::clamp)(z, 1.5, 4.6);
        fs::create_directories(dir / "Texture", ec);
        if (ec) no_write();
        created = true;
        stage("Convirtiendo las piezas y las texturas…", 0.25f);
        pieces();
        if (pr.cancel) return;
        extras();
        stage("Convirtiendo las pinturas…", 0.72f);
        paints();
        own_pictures();
        if (pr.cancel) return;
        stage("Escribiendo el bus…", 0.9f);
        lamps();
        std::vector<std::pair<int, bool>> order;
        const std::string stem = file_stem(clean_name(opt.folder), 40);
        for (int part = 0; part < mod.parts; ++part) {
            std::string paths, cabin;
            people(part, order, paths, cabin);
            const std::string n = stem_of(part);
            if (!write_text(dir / "Model" / (n + "_pasos.cfg"), paths) || !write_text(dir / "Model" / (n + "_gente.cfg"), cabin)) no_write();
            model(part);
        }
        if (opt.sounds) sound();
        script(order);
        for (int part = 0; part < mod.parts; ++part)
            if (!write_text(dir / (stem + tail_of(part)), card(part, stem))) no_write();
        // who made it goes along
        for (const char* c : {"credits.txt", "creditos.txt", "readme.txt", "leiame.txt", "license.txt", "licenca.txt"})
            if (is_file(mod.base / c)) fs::copy_file(mod.base / c, dir / c, fs::copy_options::skip_existing, ec);
        std::string keys;
        const auto key = [&](const std::string& k, const std::string& what) { keys += "  " + k + " = " + what + "\n"; };
        key("kw_m_enginestart", tr_lit("Arrancar el motor"));
        if (mod.manual) key("gear_up / gear_down", std::string(tr_lit("Subir un cambio")) + " / " + tr_lit("Bajar un cambio"));
        else key("automatic_D / N / R", tr_lit("Cambios"));
        key("parking_brake_toggle", tr_lit("Freno de mano"));
        for (const auto& d : mod.doors) key(trigger_of(d), fmt(d.side == 'r' ? "Puerta derecha %d" : "Puerta izquierda %d", d.no));
        if (!mod.doors.empty()) key("bus_doorfront5", tr_lit("Todas las puertas"));
        key("kw_wipermode_up / dn", tr_lit("Limpiaparabrisas"));
        if (air) key("pb_aire_toggle, pb_aire_mas, pb_aire_menos", tr_lit("Aire acondicionado"));
        if (sells) key("pb_boleto_1 ... 6", tr_lit("Dar el boleto"));
        keys += "\n" + std::string(tr_lit("El cartel muestra los destinos del .hof: copiá en la carpeta del bus el .hof del mapa que manejes.")) + "\n";
        const auto help = readme_text(path_utf8(named(mod.name)), true, mod.text("mod", "url"), keys);
        if (!write_utf8(dir / fs::u8path(readme_name()), help)) no_write();
        if (!opt.zip_dir.empty()) {
            stage("Guardando el .zip…", 0.93f);
            std::vector<std::pair<fs::path, std::string>> what{{dir, "Vehicles/" + opt.folder}};
            if (display || screen)
                for (const char* f : {"Feditor_Cartel.oft", "Feditor_Cartel.bmp"}) what.push_back({opt.omsi_root / "Fonts" / f, std::string("Fonts/") + f});
            const auto z = zip_bus(opt.zip_dir, opt.folder, what, help, pr);
            if (pr.cancel) return;
            if (z.empty()) note(tr_lit("No se pudo guardar el .zip: fijate si hay espacio en el disco."));
            std::lock_guard<std::mutex> lk(pr.mu);
            pr.zip = z;
        }
        if (!no_picture.empty()) note(fmt("%d texturas no estaban en el bus: esas piezas salen de un color.", static_cast<int>(no_picture.size())));
        {
            std::lock_guard<std::mutex> lk(pr.mu);
            pr.out = dir / (stem + ".bus");
        }
    }
    void undo() const { // (only what this run made)
        std::error_code ec;
        if (created) fs::remove_all(dir, ec);
    }
};

} // namespace

std::vector<BusFile> list_proton_buses(const fs::path& mods_dir) {
    std::vector<BusFile> v;
    std::error_code ec;
    for (const auto& d : {mods_dir / "buses", mods_dir}) {
        for (fs::directory_iterator it(d, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            if (lower(path_utf8(it->path().extension())) != ".ini") continue;
            const auto i = read_ini(it->path());
            if (i.get("config", "basedir").empty() && i.get("config", "models1").empty()) continue;
            auto n = i.get("mod", "name");
            v.push_back({it->path(), n.empty() ? path_utf8(it->path().stem()) : path_utf8(named(n))});
        }
        ec.clear();
        if (!v.empty()) break;
    }
    std::sort(v.begin(), v.end(), [](const BusFile& a, const BusFile& b) { return lower(a.name) < lower(b.name); });
    return v;
}

BusLook look_proton_bus(const fs::path& ini) {
    BusLook r;
    Mod m;
    const bool good = m.read(ini);
    r.name = path_utf8(named(m.name));
    if (!good) return r.why = m.why, r;
    int tris = 0, sits = 0, stands = 0, paints = 0, rain = 0;
    for (const auto& f : m.skin_files()) { // (many come as a text whose pictures were not shipped)
        const auto i = read_ini(f);
        bool there = false;
        for (int k = 1; k < 10 && !there; ++k)
            if (const auto from = i.get("skin", "skin00" + std::to_string(k)); !from.empty())
                for (const auto& d : {m.pictures, m.skins, m.base}) there = there || is_file(d / named(from).filename()) || is_file(d / (named(from).stem().wstring() + L".png"));
        paints += there;
    }
    bool air = false, back_view = false;
    for (const auto& f : m.models) {
        File3ds d;
        if (!read_3ds(f, d) || d.meshes.empty()) return r.why = tr_lit("Este bus está protegido por su autor o en un formato cerrado, y no se abre."), r;
        for (const auto& q : d.meshes) {
            const auto n = "_" + lower(q.name) + "_";
            if (has(n, "_sit_")) ++sits;
            else if (has(n, "_stand_")) ++stands;
            else tris += static_cast<int>(q.t.size());
            rain += has(n, "_windows_wet");
            air = air || has(n, "_airconditioner_"), back_view = back_view || has(n, "_reverse_camera_screen_");
        }
    }
    r.ok = true;
    r.passes.push_back(fmt("Carrocería e interior con sus texturas: %d triángulos", tris));
    if (paints) r.passes.push_back(fmt("%d pinturas", paints));
    r.passes.push_back(fmt("%d ejes con sus ruedas", static_cast<int>(m.axles.size())));
    if (!m.doors.empty()) r.passes.push_back(fmt("%d puertas que se abren", static_cast<int>(m.doors.size())));
    if (sits + stands) r.passes.push_back(fmt("%d asientos y %d lugares de pie", sits, stands));
    r.passes.push_back(tr_lit("Puesto del chofer: volante, relojes, testigos y espejos"));
    r.passes.push_back(tr_lit("Luces de afuera y de adentro"));
    r.passes.push_back(tr_lit("Motor, caja, frenos y peso, aproximados"));
    if (!m.sounds.s.empty()) r.passes.push_back(tr_lit("Sonidos del motor, las puertas y la bocina"));
    if (m.truck) r.passes.push_back(tr_lit("El camión con su remolque"));
    else if (m.parts == 3) r.passes.push_back(tr_lit("Las tres partes del biarticulado, con sus dos fuelles"));
    else if (m.joined) r.passes.push_back(tr_lit("Las dos partes del articulado, con su fuelle"));
    if (m.has_manual) r.passes.push_back(tr_lit("La caja manual, con su embrague"));
    if (rain) r.passes.push_back(tr_lit("Las gotas en los vidrios y el limpiaparabrisas"));
    if (!m.truck) r.passes.push_back(tr_lit("Venta de boletos, con una boletera de Feditor"));
    if (air || section(m.ini, "air_conditioner")) r.passes.push_back(tr_lit("Aire acondicionado, con su temperatura"));
    if (back_view) r.passes.push_back(tr_lit("La pantalla de la cámara de atrás"));
    r.can_manual = m.has_manual && m.has_auto, r.manual = m.manual;
    if (m.axles.size() > 4) r.lost.push_back(tr_lit("OMSI cuenta hasta cuatro ejes: los demás giran igual que el cuarto"));
    r.lost.push_back(tr_lit("La cobradora sentada y los botones propios del tablero digital"));
    return r;
}

void run_bus_import(const BusImportOptions& opt, Progress& pr) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED); // (the pictures' decoder)
    {
        In i{opt, pr};
        try {
            i.run();
            if (pr.cancel) i.undo();
            pr.ok = !pr.cancel;
        } catch (const std::exception& e) {
            log::warn(std::string("proton bus import: ") + e.what());
            i.undo();
            std::lock_guard<std::mutex> lk(pr.mu);
            pr.error = e.what();
        }
    }
    if (SUCCEEDED(co)) CoUninitialize();
    pr.frac = 1.f;
    pr.done = true;
}

} // namespace omsi::proton

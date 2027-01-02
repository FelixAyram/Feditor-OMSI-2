#include "beamng/bng_torque.hpp"

#include "beamng/bng_vfs.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <unordered_map>

namespace bng {

namespace {
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

struct Script {
    std::string_view s;
    std::size_t i = 0;
    [[nodiscard]] bool end() const { return i >= s.size(); }
    void blank() { // and comments
        for (;;) {
            while (!end() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
            if (s.substr(i, 2) == "//") i = (std::min)(s.find('\n', i), s.size());
            else if (s.substr(i, 2) == "/*") i = (std::min)(s.find("*/", i), s.size() - 2) + 2;
            else return;
        }
    }
    [[nodiscard]] bool in_word() const { return !end() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '_' || s[i] == '$' || s[i] == '%' || s[i] == ':'); }
    std::string word() {
        const auto a = i;
        while (in_word()) ++i;
        return std::string(s.substr(a, i - a));
    }
    std::string quoted() { // from its first mark
        const char q = s[i++];
        std::string o;
        for (; !end() && s[i] != q; ++i) {
            if (s[i] == '\\' && i + 1 < s.size()) {
                const char c = s[++i];
                o += c == 'n' ? '\n' : c == 't' ? '\t' : c;
            } else o += s[i];
        }
        if (!end()) ++i;
        return o;
    }
    static bool opens(const std::string& w) {
        const auto l = lower(w);
        return l == "new" || l == "singleton" || l == "datablock";
    }
    bool object(TorqueObject& o, int depth) { // after "new"
        blank();
        o.cls = word();
        blank();
        if (o.cls.empty() || end() || s[i] != '(') return false;
        ++i, blank();
        if (!end() && (s[i] == '"' || s[i] == '\'')) o.name = quoted();
        else o.name = word();
        if (const auto k = o.name.find(':'); k != std::string::npos) o.name.resize(k); // (its parent)
        while (!end() && s[i] != ')') ++i;
        if (!end()) ++i;
        blank();
        if (end() || s[i] != '{') return true; // one without a body
        ++i;
        body(o, depth);
        return true;
    }
    void body(TorqueObject& o, int depth) {
        for (;;) {
            blank();
            if (end()) return;
            if (s[i] == '}') {
                ++i;
                return;
            }
            const std::string key = word();
            if (key.empty()) {
                if (s[i] == '"') quoted();
                else ++i;
                continue;
            }
            if (opens(key)) {
                TorqueObject k;
                if (depth < 64 && object(k, depth + 1)) o.kids.push_back(std::move(k));
                continue;
            }
            std::string full = key;
            blank();
            if (!end() && s[i] == '[') {
                while (!end() && s[i] != ']') full += s[i++];
                if (!end()) full += s[i++];
                blank();
            }
            if (end() || s[i] != '=') continue;
            ++i, blank();
            std::string v;
            if (!end() && (s[i] == '"' || s[i] == '\'')) v = quoted();
            else
                while (!end() && s[i] != ';' && s[i] != '\n' && s[i] != '}') v += s[i++];
            while (!v.empty() && std::isspace(static_cast<unsigned char>(v.back()))) v.pop_back();
            // (names do not care about their case here)
            auto& have = o.fields.members();
            const auto it = std::find_if(have.begin(), have.end(), [&](const auto& m) { return lower(m.first) == lower(full); });
            if (it == have.end()) o.fields.set(full, JsonValue::make_string(v));
            else if (lower(full) != "node") it->second = JsonValue::make_string(v);
            else {
                if (!it->second.is_array()) {
                    auto list = JsonValue::make_array();
                    list.push_back(it->second);
                    it->second = std::move(list);
                }
                it->second.push_back(JsonValue::make_string(v));
            }
        }
    }
};

const JsonValue& field(const TorqueObject& o, std::string_view lower_name) {
    static const JsonValue none;
    for (const auto& [k, v] : o.fields.members())
        if (lower(k) == lower_name) return v;
    return none;
}
JsonValue numbers(const std::string& s) { // "1 2 3" -> [1,2,3]
    auto a = JsonValue::make_array();
    const char* p = s.c_str();
    for (char* e = nullptr;; p = e) {
        const double d = std::strtod(p, &e);
        if (e == p) return a;
        a.push_back(JsonValue::make_number(std::isfinite(d) ? d : 0));
    }
}

void rows_of(const TorqueObject& o, const std::string& parent, int& unnamed, std::vector<JsonValue>& out) {
    // the names the new format gives its fields
    static const std::unordered_map<std::string, std::string> known = [] {
        std::unordered_map<std::string, std::string> m;
        for (const char* k : {"position", "scale", "shapeName", "collisionType", "terrainFile", "maxHeight", "squareSize", "material", "topMaterial", "bottomMaterial", "sideMaterial", "textureLength", "breakAngle", "renderPriority", "drivability", "oneWay", "looped",
                              "flipDirection", "lanesLeft", "lanesRight", "autoLanes", "overObjects", "radius", "range", "color", "brightness", "innerAngle", "outerAngle", "filename", "dataFile", "isEnabled"})
            m.emplace(lower(k), k);
        return m;
    }();
    auto r = JsonValue::make_object();
    std::string name = o.name;
    if (name.empty() && !o.kids.empty()) name = "group_" + std::to_string(++unnamed);
    r.set("class", JsonValue::make_string(o.cls));
    if (!name.empty()) r.set("name", JsonValue::make_string(name));
    if (!parent.empty()) r.set("__parent", JsonValue::make_string(parent));
    for (const auto& [k, v] : o.fields.members()) {
        const auto l = lower(k);
        if (l == "node") {
            auto list = JsonValue::make_array();
            if (v.is_array())
                for (const auto& n : v.items()) list.push_back(numbers(n.as_string()));
            else list.push_back(numbers(v.as_string()));
            r.set("nodes", std::move(list));
        } else if (l == "rotation") {
            if (const auto q = numbers(v.as_string()); q.size() >= 4) r.set("rotationMatrix", json_rotation_matrix(mat3_from_torque_rotation(q[0].as_float(), q[1].as_float(), q[2].as_float(), q[3].as_float())));
        } else if (const auto it = known.find(l); it != known.end()) {
            auto n = numbers(v.as_string());
            r.set(it->second, (l == "color" || l == "position" || l == "scale") && n.size() >= 3 ? std::move(n) : v);
        } else r.set(k, v);
    }
    out.push_back(std::move(r));
    for (const auto& k : o.kids) rows_of(k, name, unnamed, out);
}
} // namespace

std::vector<TorqueObject> parse_torque(std::string_view text) {
    std::vector<TorqueObject> out;
    Script t{text};
    for (;;) {
        t.blank();
        if (t.end()) return out;
        if (text[t.i] == '"') {
            t.quoted();
            continue;
        }
        const auto w = t.word();
        if (w.empty()) ++t.i;
        else if (TorqueObject o; Script::opens(w) && t.object(o, 0)) out.push_back(std::move(o));
    }
}

Mat3 mat3_from_torque_rotation(float ax, float ay, float az, float degrees) {
    const float len = std::sqrt(ax * ax + ay * ay + az * az);
    if (!(len > 1e-6f)) return mat3_identity();
    ax /= len, ay /= len, az /= len;
    const float a = -degrees * 0.01745329252f, c = std::cos(a), s = std::sin(a), t = 1.f - c;
    return {t * ax * ax + c,      t * ax * ay - s * az, t * ax * az + s * ay,
            t * ax * ay + s * az, t * ay * ay + c,      t * ay * az - s * ax,
            t * ax * az - s * ay, t * ay * az + s * ax, t * az * az + c};
}

std::string old_scene_file(const Vfs& vfs, const std::string& level_dir) {
    std::string best;
    for (const auto& p : vfs.list(level_dir + "/", ".mis")) {
        if (p.find('/', level_dir.size() + 1) != std::string::npos) continue;
        const auto leaf = p.substr(level_dir.size() + 1);
        if (leaf == lower(level_dir.substr(level_dir.find_last_of('/') + 1)) + ".mis") return p; // the one the game opens
        if (best.empty() || p < best) best = p;
    }
    return best;
}

std::vector<JsonValue> old_scene_rows(std::string_view text) {
    std::vector<JsonValue> out;
    int unnamed = 0;
    for (const auto& o : parse_torque(text)) rows_of(o, {}, unnamed, out);
    return out;
}

JsonValue old_materials(std::string_view text) {
    auto all = JsonValue::make_object();
    for (const auto& o : parse_torque(text)) {
        const auto cls = lower(o.cls);
        auto m = JsonValue::make_object();
        m.set("class", JsonValue::make_string(o.cls));
        if (cls == "terrainmaterial") {
            for (const auto& [k, v] : o.fields.members()) m.set(k, v);
            for (const auto& [from, to] : {std::pair{"diffusemap", "baseColorBaseTex"}, {"detailmap", "baseColorDetailTex"}, {"normalmap", "normalBaseTex"}, {"macromap", "baseColorMacroTex"}, {"diffusesize", "diffuseSize"}, {"detailsize", "detailSize"}, {"internalname", "internalName"}})
                if (const auto& v = field(o, from); !v.is_null()) m.set(to, v);
            const auto key = o.name.empty() ? "TerrainMaterial_" + field(o, "internalname").as_string() : o.name;
            all.set(key, std::move(m));
        } else if (cls == "material" || cls == "custommaterial") {
            auto st = JsonValue::make_object();
            const auto first = [&](const std::string& n) -> const JsonValue& { // of its first layer
                const auto& v = field(o, n + "[0]");
                return v.is_null() ? field(o, n) : v;
            };
            for (const auto& [from, to] : {std::pair{"diffusemap", "colorMap"}, {"colormap", "colorMap"}, {"normalmap", "normalMap"}, {"specularmap", "specularMap"}, {"detailmap", "detailMap"}, {"detailnormalmap", "detailNormalMap"}})
                if (const auto& v = first(from); !v.as_string().empty()) st.set(to, v);
            for (const auto& [from, to] : {std::pair{"diffusecolor", "diffuseColor"}, {"detailscale", "detailScale"}})
                if (auto n = numbers(first(from).as_string()); n.size() >= 2) st.set(to, std::move(n));
            if (const auto& v = first("vertcolor"); !v.is_null()) st.set("vertColor", v);
            auto stages = JsonValue::make_array();
            stages.push_back(std::move(st));
            m.set("name", JsonValue::make_string(o.name));
            if (const auto& v = field(o, "mapto"); !v.as_string().empty() && v.as_string() != "unmapped_mat") m.set("mapTo", v);
            for (const auto& [from, to] : {std::pair{"alphatest", "alphaTest"}, {"alpharef", "alphaRef"}, {"doublesided", "doubleSided"}, {"translucent", "translucent"}})
                if (const auto& v = field(o, from); !v.is_null()) m.set(to, v);
            if (field(o, "translucent").as_bool()) // (written even where it has no effect)
                if (const auto& v = field(o, "translucentblendop"); lower(v.as_string()) != "none") m.set("translucentBlendOp", v);
            m.set("Stages", std::move(stages));
            if (!o.name.empty()) all.set(o.name, std::move(m));
        }
    }
    return all;
}

void load_old_forest(const Vfs& vfs, Level& lvl) {
    if (const auto t = vfs.read_text(lvl.info.dir + "/art/forest/managedItemData.cs"))
        for (const auto& o : parse_torque(*t)) {
            if (lower(o.cls) != "tsforestitemdata") continue;
            ForestItemType ft;
            const auto& inner = field(o, "internalname").as_string();
            ft.name = inner.empty() ? o.name : inner;
            const auto& file = field(o, "shapefile").as_string();
            ft.shape_file = vfs.resolve_shape(file, lvl.info.dir);
            ft.radius = static_cast<float>(field(o, "radius").as_number_lenient(1.0));
            ft.raw = o.fields;
            ft.raw.set("shapeFile", JsonValue::make_string(file));
            const int at = static_cast<int>(lvl.forest_types.size());
            lvl.forest_type_by_name[ft.name] = at;
            if (!o.name.empty()) lvl.forest_type_by_name.emplace(o.name, at);
            lvl.forest_types.push_back(std::move(ft));
        }
    std::vector<std::string> files;
    for (const auto& o : lvl.objects) {
        if (o.cls != "Forest") continue;
        const auto& n = o.raw.get("dataFile").as_string();
        if (n.empty()) continue;
        auto p = Vfs::normalize(n);
        if (!vfs.exists(p)) p = Vfs::normalize(lvl.info.dir + "/" + p.substr(p.find_last_of('/') + 1)); // (a level given another name)
        if (vfs.exists(p) && std::find(files.begin(), files.end(), p) == files.end()) files.push_back(p);
    }
    for (const auto& f : files) {
        const auto t = vfs.read_text(f);
        JsonValue j;
        if (!t || !json_parse(*t, j).ok || !j.is_object()) {
            lvl.warnings.push_back("bosque no legible: " + f);
            continue;
        }
        for (const auto& [type, list] : j.members()) {
            if (!list.is_array()) continue; // "format"
            auto it = lvl.forest_type_by_name.find(type);
            if (it == lvl.forest_type_by_name.end()) {
                ForestItemType ft;
                ft.name = type;
                it = lvl.forest_type_by_name.emplace(type, static_cast<int>(lvl.forest_types.size())).first;
                lvl.forest_types.push_back(std::move(ft));
            }
            for (const auto& a : list.items()) { // x y z, a quaternion x y z w, scale
                if (!a.is_array() || a.size() < 8) continue;
                ForestInstance fi;
                fi.id = static_cast<std::uint32_t>(lvl.forest.size());
                fi.type = it->second;
                for (std::size_t k = 0; k < 3; ++k) fi.pos[k] = a[k].as_float();
                const float w = (std::clamp)(a[6].as_float(1.f), -1.f, 1.f);
                fi.rot = mat3_from_torque_rotation(a[3].as_float(), a[4].as_float(), a[5].as_float(), 2.f * std::acos(w) * 57.29577951f);
                fi.scale = a[7].as_float(1.f);
                lvl.forest.push_back(fi);
            }
        }
    }
}

} // namespace bng

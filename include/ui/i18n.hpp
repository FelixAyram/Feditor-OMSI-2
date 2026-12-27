#pragma once

#include <cstddef>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace omsi::ui::i18n {

// (saved by number: add at the end)
enum class Lang { Es = 0, En = 1, De = 2, Fr = 3, Pt = 4, Ru = 5, Zh = 6, It = 7, Pl = 8, Uk = 9, Cs = 10, Tr = 11, Hu = 12, Ko = 13, Ja = 14, Nl = 15, Ro = 16, Lb = 17 };
inline constexpr int kLangCount = 18;
inline Lang lang_from_int(int i) { return i >= 0 && i < kLangCount ? static_cast<Lang>(i) : Lang::En; }
// each language by its own name
inline const char* lang_name(int i) {
    static const char* const n[kLangCount] = {"Español", "English", "Deutsch", "Français", "Português", "Русский", "中文",
                                                "Italiano", "Polski", "Українська", "Čeština", "Türkçe",
                                                "Magyar", "한국어", "日本語", "Nederlands", "Română", "Lëtzebuergesch"};
    return i >= 0 && i < kLangCount ? n[i] : n[1];
}
// ... and by its English one, where the letters are missing on this PC (ui_lang_name() in imgui_overlay.hpp chooses)
inline const char* lang_name_en(int i) {
    static const char* const n[kLangCount] = {"Spanish", "English", "German", "French", "Portuguese", "Russian", "Chinese",
                                                "Italian", "Polish", "Ukrainian", "Czech", "Turkish",
                                                "Hungarian", "Korean", "Japanese", "Dutch", "Romanian", "Luxembourgish"};
    return i >= 0 && i < kLangCount ? n[i] : n[1];
}
// The k-th language of a list to choose from: Latin letters from A to Z, then Cyrillic, then the Asian ones.
inline int lang_in_list(int k) {
    static const Lang o[] = {Lang::Cs, Lang::De, Lang::En, Lang::Es, Lang::Fr, Lang::It, Lang::Lb, Lang::Hu, Lang::Nl,
                             Lang::Pl, Lang::Pt, Lang::Ro, Lang::Tr, Lang::Ru, Lang::Uk, Lang::Ja, Lang::Ko, Lang::Zh};
    static_assert(sizeof(o) / sizeof(o[0]) == kLangCount);
    return k >= 0 && k < kLangCount ? static_cast<int>(o[k]) : 1;
}
// The language of Windows, -1 when the editor does not have it (i18n_more.cpp).
int lang_from_windows();
// The languages after English go through the English text (i18n_more.cpp); a text without a translation stays in
// English.
const char* from_english(Lang l, const char* en);

inline Lang& state() {
    static Lang lang = Lang::Es;
    return lang;
}
inline void set_language(Lang l) { state() = l; }
inline Lang language() { return state(); }
inline const char* language_code() {
    static const char* const c[kLangCount] = {"es", "en", "de", "fr", "pt", "ru", "zh", "it", "pl", "uk", "cs", "tr", "hu", "ko", "ja", "nl", "ro", "lb"};
    return c[static_cast<int>(state())];
}
inline const char* pick(const char* es, const char* en) {
    if (state() == Lang::Es) return es;
    if (state() == Lang::En || !en) return en;
    return from_english(state(), en);
}


struct Entry {
    const char* key;
    const char* es;
    const char* en;
};

inline const Entry* table(std::size_t& count) {
    static const Entry kTable[] = {
        // Existing strings (kept so old call sites keep working).
        {"btn.download_aerial", "Descargar ortofoto", "Download aerial"},
        {"btn.download_dem", "Descargar DEM", "Download DEM"},
        {"btn.import_dem", "Importar DEM", "Import DEM"},
        {"dem.hint", "DEM: elige proveedor y resolucion; se alinea al tile activo.",
         "DEM: pick provider and resolution; aligned to the active tile."},
        {"terrain.view_only", "Solo visualizacion: brush deshabilitado.",
         "View only: brush disabled."},
        {"terrain.brush_circle_hint", "Brush circular (radio en metros).",
         "Circular brush (radius in meters)."},
        {"opt.tile_radius", "Radio de tiles cargados (editor).", "Loaded tile radius (editor)."},
        {"opt.visual_radius", "Radio visual / culling.", "Visual radius / culling."},

        // Tool tabs.
        {"tool.tile", "Tile", "Tile"},
        {"tool.object", "Objeto", "Object"},
        {"tool.spline", "Spline", "Spline"},
        {"tool.terrain", "Terreno", "Terrain"},
        {"tool.traffic", "Trafico", "Traffic"},
        {"tool.tracks", "Tracks", "Tracks"},
        {"tool.station", "Est.", "Stn."},
        {"tool.splineexp", "SplExp", "SplExp"},
        {"tool.signals", "Senales", "Signals"},

        // Common actions.
        {"common.new", "Nuevo", "New"},
        {"common.delete", "Borrar", "Delete"},
        {"common.save", "Guardar", "Save"},
        {"common.save_sco", "Guardar .sco", "Save .sco"},
        {"common.close", "Cerrar", "Close"},
        {"common.cancel", "Cancelar", "Cancel"},
        {"common.undo", "Deshacer", "Undo"},
        {"common.redo", "Rehacer", "Redo"},
        {"common.apply", "Aplicar", "Apply"},
        {"common.add", "Agregar", "Add"},
        {"common.none", "Ninguno", "None"},
        {"common.delete_selected", "Borrar seleccion", "Delete selection"},

        // Path editor.
        {"paths.title", "Paths .sco", "Paths .sco"},
        {"paths.tab.paths", "Paths", "Paths"},
        {"paths.tab.traffic", "Semaforos", "Traffic lights"},
        {"paths.tab.props", "Props", "Props"},
        {"paths.tab.textures", "Texturas", "Textures"},
        {"paths.new", "+ Path", "+ Path"},
        {"paths.hide_model", "Ocultar modelo", "Hide model"},
        {"paths.only_active", "Solo path activo", "Active path only"},
        {"paths.hide_nodes", "Ocultar nodos", "Hide nodes"},
        {"paths.style", "Estilo de paths", "Path style"},
        {"paths.style.original", "Original (3D)", "Original (3D)"},
        {"paths.style.modern", "Moderno (pagina)", "Modern (page)"},
        {"paths.no_selection", "Sin path seleccionado", "No path selected"},
        {"paths.x", "X", "X"},
        {"paths.y", "Y", "Y"},
        {"paths.z", "Z", "Z"},
        {"paths.heading", "Heading", "Heading"},
        {"paths.radius", "Radio", "Radius"},
        {"paths.length", "Largo", "Length"},
        {"paths.width", "Ancho", "Width"},
        {"paths.grad_start", "Grad inicial", "Grad start"},
        {"paths.grad_end", "Grad final", "Grad end"},
        {"paths.kind", "Tipo", "Kind"},
        {"paths.dir", "Direccion", "Direction"},
        {"paths.turn", "Giro", "Turn"},
        {"paths.traffic_light", "Semaforo", "Traffic light"},
        {"paths.crossing", "Problema cruce", "Crossing problem"},
        {"paths.block", "Bloquear path", "Block path"},
        {"kind.street", "Calle", "Street"},
        {"kind.sidewalk", "Vereda", "Sidewalk"},
        {"kind.rail", "Riel", "Rail"},
        {"kind.air", "Aire", "Air"},
        {"dir.forward", "Sentido", "Forward"},
        {"dir.reverse", "Reverso", "Reverse"},
        {"dir.both", "Ambos", "Both"},
        {"turn.none", "Ninguno", "None"},
        {"turn.straight", "Recto", "Straight"},
        {"turn.left", "Izquierda", "Left"},
        {"turn.right", "Derecha", "Right"},

        // Traffic lights.
        {"tl.group", "Grupo de semaforos", "Traffic light group"},
        {"tl.cycle", "Ciclo (s)", "Cycle (s)"},
        {"tl.add_light", "+ Luz", "+ Light"},
        {"tl.del_light", "Borrar luz", "Delete light"},
        {"tl.name", "Nombre", "Name"},
        {"tl.approach", "Approachdist (m)", "Approach dist (m)"},
        {"tl.time", "Tiempo luz", "Light time"},
        {"tl.add_phase", "+ Fase", "+ Phase"},

        // Props.
        {"props.friendly", "friendlyname", "friendlyname"},
        {"props.complexity", "complexity", "complexity"},
        {"props.rendertype", "rendertype", "rendertype"},
        {"props.absheight", "absheight", "absheight"},
        {"props.onlyeditor", "onlyeditor", "onlyeditor"},
        {"props.nocollision", "nocollision", "nocollision"},
        {"props.fixed", "fixed", "fixed"},
        {"props.lightmap", "LightMapMapping", "LightMapMapping"},

        // Textures / view.
        {"tex.arrows", "Ver flechas", "Show arrows"},
        {"tex.width", "Ancho real", "Real width"},
        {"tex.opacity", "Opacidad", "Opacity"},
        {"tex.view", "Vista", "View"},

        // AA popup.
        {"aa.join_with", "AA - unir con el path destino:", "AA - join with target path:"},
        {"aa.at_start", "Al inicio", "At start"},
        {"aa.at_end", "Al final", "At end"},

        // Language menu.
        {"menu.language", "Idioma", "Language"},
        {"menu.spanish", "Espanol", "Spanish"},
        {"menu.english", "Ingles", "English"},
    };
    count = sizeof(kTable) / sizeof(kTable[0]);
    return kTable;
}

// Translate with an explicit Spanish default (for keys not in the table yet).
inline const char* tr(const char* key, const char* es_default) {
    if (!key) return "";
    static const std::unordered_map<std::string_view, const Entry*> m = [] {
        std::unordered_map<std::string_view, const Entry*> r;
        std::size_t n = 0;
        const Entry* t = table(n);
        for (std::size_t i = 0; i < n; ++i) r.emplace(t[i].key, &t[i]);
        return r;
    }();
    if (const auto it = m.find(std::string_view(key)); it != m.end()) {
        if (const char* t = pick(it->second->es, it->second->en)) return t;
        if (it->second->es) return it->second->es;
    }
    return es_default ? es_default : key;
}

inline const char* tr(const char* key) { return tr(key, key); }

// The interface texts written in the code, by the text itself (the tables are in ui/i18n_lit.cpp, built once: a hash
// lookup per call, the UI asks thousands of times a frame).
using LitPair = std::pair<const char*, const char*>; // (es, en)
const std::unordered_map<std::string_view, LitPair>& lit_map();
inline const char* tr_lit(const char* src) {
    if (!src) return "";
    const auto& m = lit_map();
    const auto it = m.find(std::string_view(src));
    if (it == m.end()) return src;
    const char* t = pick(it->second.first, it->second.second);
    return t ? t : src;
}

// Wide literals (Win32 message boxes): the same table, through UTF-8.
inline std::string i18n_w_to_u8(const wchar_t* w) {
    std::string o;
    for (; *w; ++w) {
        unsigned long c = static_cast<unsigned long>(*w);
        if (c >= 0xD800 && c <= 0xDBFF && w[1] >= 0xDC00 && w[1] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (static_cast<unsigned long>(w[1]) - 0xDC00);
            ++w;
        }
        if (c < 0x80) {
            o += static_cast<char>(c);
        } else if (c < 0x800) {
            o += static_cast<char>(0xC0 | (c >> 6));
            o += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            o += static_cast<char>(0xE0 | (c >> 12));
            o += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            o += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            o += static_cast<char>(0xF0 | (c >> 18));
            o += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            o += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            o += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return o;
}
inline std::wstring i18n_u8_to_w(const char* s) {
    std::wstring o;
    const auto* p = reinterpret_cast<const unsigned char*>(s);
    while (*p) {
        unsigned long c = *p++;
        const int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (extra) c &= (0x3Fu >> extra);
        for (int k = 0; k < extra && (*p & 0xC0) == 0x80; ++k) c = (c << 6) | (*p++ & 0x3F);
        if (c >= 0x10000) {
            c -= 0x10000;
            o += static_cast<wchar_t>(0xD800 + (c >> 10));
            o += static_cast<wchar_t>(0xDC00 + (c & 0x3FF));
        } else {
            o += static_cast<wchar_t>(c);
        }
    }
    return o;
}
inline const wchar_t* tr_litw(const wchar_t* src) {
    if (!src) return L"";
    const std::string u8 = i18n_w_to_u8(src);
    const auto& m = lit_map();
    const auto it = m.find(std::string_view(u8));
    if (it == m.end()) return src;
    const char* t = pick(it->second.first, it->second.second);
    if (!t) return src;
    static std::unordered_map<std::string, std::wstring> cache;
    auto c = cache.find(t);
    if (c == cache.end()) c = cache.emplace(t, i18n_u8_to_w(t)).first;
    return c->second.c_str();
}

} // namespace omsi::ui::i18n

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

// Translate a Spanish UI literal (incremental wrapping of existing strings). Returns the English
// translation when the language is EN, otherwise the original Spanish text.
struct LitEntry {
    const char* es;
    const char* en;
};
inline const LitEntry* lit_table(std::size_t& count) {
    static const LitEntry kTable[] = {
        // LIT_TABLE_BEGIN
        {"Archivo", "File"},
        {"Herramientas", "Tools"},
        {"Vista", "View"},
        {"Estado", "Status"},
        {"Contenido", "Content"},
        {"Contenido del editor", "Editor content"},
        {"Attachados", "Attached"},
        {"Instancia", "Instance"},
        {"Instancias", "Instances"},
        {"Catálogo…", "Catalog…"},
        {"Cargar mapa (global.cfg)...", "Load map (global.cfg)..."},
        {"Abrir tile .map...", "Open tile .map..."},
        {"Guardar prefs UI", "Save UI prefs"},
        {"Atajos…", "Shortcuts…"},
        {"Opciones editor…", "Editor options…"},
        {"Bake mesh .o3d", "Bake mesh .o3d"},
        {"Editar mesh .o3d…", "Edit mesh .o3d…"},
        {"Editar paths .sco", "Edit paths .sco"},
        {"Seleccionar SLI (bake)", "Select SLI (bake)"},
        {"Reemplazar por .sco", "Replace with .sco"},
        {"Calidad adaptar", "Adapt quality"},
        {"Adaptar spline ahora", "Adapt spline now"},
        {"Creador de splines…", "Spline creator…"},
        {"Flechas spline", "Spline arrows"},
        {"Flechas path", "Path arrows"},
        {"Flechas 3D (path + spline)", "3D arrows (path + spline)"},
        {"Ocultar nodos", "Hide nodes"},
        {"Modo peaton (primera persona)", "Walk mode (first person)"},
        {"Rails path", "Path rails"},
        {"Ocultar splines [onlyeditor] (malla)", "Hide [onlyeditor] splines (mesh)"},
        {"Límite texturas 256px", "Texture limit 256px"},
        {"Hora / fecha (estaciones + luz)", "Time / date (seasons + light)"},
        {"Hora", "Hour"},
        {"Mes", "Month"},
        {"Día", "Day"},
        {"Clima id", "Weather id"},
        {"Sombras solares (CSM)", "Sun shadows (CSM)"},
        {"Radio tiles", "Tile radius"},
        {"Radio visual (m)", "Visual radius (m)"},
        {"Atajos del editor", "Editor shortcuts"},
        {"Restaurar predeterminados", "Restore defaults"},
        {"Función", "Function"},
        {"Atajo", "Shortcut"},
        {"Cambiar", "Change"},
        {"Pincel", "Brush"},
        {"Subir", "Raise"},
        {"Bajar", "Lower"},
        {"Altura fija", "Set height"},
        {"Pintar capa", "Paint layer"},
        {"Goma capa", "Erase layer"},
        {"Ajustar a SLI/SCO", "Fit to SLI/SCO"},
        {"Tamano (m)", "Size (m)"},
        {"Velocidad", "Speed"},
        {"Capa suelo", "Ground layer"},
        {"Nueva capa", "New layer"},
        {"Editar capa", "Edit layer"},
        {"Borrar capa", "Delete layer"},
        {"Lazo", "Lasso"},
        {"Editar vertices", "Edit vertices"},
        {"Set Rules", "Set rules"},
        {"Grupo unsched", "Unsched group"},
        {"Aplicar regla", "Apply rule"},
        {"Sin unsched_vehgroups.txt en el mapa", "No unsched_vehgroups.txt in the map"},
        {"Tile activo", "Active tile"},
        {"Borrar tile", "Delete tile"},
        {"Convertir a world coordinates", "Convert to world coordinates"},
        {"Abrir .map", "Open .map"},
        {"Origen geo", "Geo origin"},
        {"Ref lat", "Ref lat"},
        {"Ref lon", "Ref lon"},
        {"Aerial", "Aerial"},
        {"Satelite", "Satellite"},
        {"Mostrar aerial en tile", "Show aerial on tile"},
        {"Tile bake", "Tile bake"},
        {"Partes", "Parts"},
        {"Bake en curso…", "Baking…"},
        {"Bake in .o3d", "Bake to .o3d"},
        {"Clean bake .o3d", "Clean bake .o3d"},
        {"Bake in .fbx", "Bake to .fbx"},
        {"Clean .fbx", "Clean .fbx"},
        {"Open folder bake", "Open bake folder"},
        {"Guardar nombre en global.cfg", "Save name to global.cfg"},
        {"Sin objeto seleccionado — clic en el 3D o en la lista", "No object selected — click in 3D or in the list"},
        {"Sin spline seleccionada — clic en el 3D o en la lista", "No spline selected — click in 3D or in the list"},
        {"Largo", "Length"},
        {"Radio", "Radius"},
        {"Radio = 0 (recto)", "Radius = 0 (straight)"},
        {"Complete", "Complete"},
        {"Split", "Split"},
        {"Align start", "Align start"},
        {"Align end", "Align end"},
        {"Mirror", "Mirror"},
        {"Mirror grupal", "Group mirror"},
        {"Cargar .sco/.sli", "Load .sco/.sli"},
        {"Escanear carpeta", "Scan folder"},
        {"Abrir carpeta", "Open folder"},
        {"Ver en .map", "Show in .map"},
        {"Editar archivo", "Edit file"},
        {"Recargar", "Reload"},
        {"Creador splines", "Spline creator"},
        {"Filtrar catalogo...", "Filter catalog..."},
        {"Lista A-Z", "A-Z list"},
        {"Agrupados por groups", "Grouped by [groups]"},
        {"Buscar instancia por nombre/SCO/SLI…", "Search instance by name/SCO/SLI…"},
        {"(oculto)", "(hidden)"},
        {"Quitar de favoritos", "Remove from favorites"},
        {"Agregar a favoritos (seccion activa)", "Add to favorites (active section)"},
        {"Biblioteca", "Library"},
        {"Buscar SCO/SLI…", "Search SCO/SLI…"},
        {"Favoritos", "Favorites"},
        {"Presets", "Presets"},
        {"Aerosol", "Spray"},
        {"Zona (m)", "Zone (m)"},
        {"Separación (m)", "Spacing (m)"},
        {"Definición", "Definition"},
        {"Cantidad 0=sin límite", "Count 0=no limit"},
        {"Forma", "Shape"},
        {"Rotación yaw (°)", "Yaw rotation (°)"},
        {"Guardar cambios", "Save changes"},
        {"Guardar favorito en lista", "Save favorite to list"},
        {"Guardar seleccion", "Save selection"},
        {"Aceptar", "OK"},
        {"Cancelar", "Cancel"},
        {"Cancelar pick", "Cancel pick"},
        {"Pick SCO en 3D", "Pick SCO in 3D"},
        {"Círculo", "Circle"},
        {"Cuadrado", "Square"},
        {"Seleccion", "Selection"},
        {"Guardar", "Save"},
        {"Nombre", "Name"},
        {"Lista", "List"},
        {"Orden", "Order"},
        {"Invertir", "Invert"},
        {"Ir", "Go"},
        {"Ruta", "Path"},
        {"Previsualizar", "Preview"},
        {"Desocultar", "Unhide"},
        {"Ocultar (H)", "Hide (H)"},
        {"Stick terreno", "Stick to terrain"},
        {"Spawn en meshes", "Spawn on meshes"},
        {"Spawn mesh", "Spawn mesh"},
        {"Pegar cadena", "Stick chain"},
        {"Rellenar cad.", "Fill chain."},
        {"Generar al azar", "Random spawn"},
        {"Activar aerosol (LMB sostenido)", "Arm spray (hold LMB)"},
        {"Sin carpeta escaneada", "No folder scanned"},
        {"Pick activo: click SCOs (no pinta hasta cancelar)", "Pick active: click SCOs (does not paint until cancel)"},
        {"Pestaña en desarrollo — usa las acciones del menu Archivo/Herramientas.", "Tab under development — use the File/Tools menu actions."},
        {"Align pitch/bank", "Align pitch/bank"},
        {"Semaforos x5", "Traffic lights x5"},
        {"Escanear carpeta##side", "Scan folder##side"},
        {"Escanear esta carpeta", "Scan this folder"},
        {"Buscar por nombre...", "Search by name..."},
        {"Indexando…", "Indexing…"},
        {"Seleccionar spline", "Select spline"},
        {"Position", "Position"},
        {"Rotation", "Rotation"},
        {"Parent", "Parent"},
        {"Attach", "Attach"},
        {"Attach spl", "Attach spl"},
        {"AlignTerrain", "AlignTerrain"},
        {"Tangential to spline", "Tangential to spline"},
        {"Repeat step", "Repeat step"},
        {"Repeat range", "Repeat range"},
        {"Editor OMSI", "OMSI Editor"},
        {"Opciones del editor", "Editor options"},
        {"(sin fisica v1)", "(no physics v1)"},
        {"(sin nombre)", "(no name)"},
        {"+ lista", "+ list"},
        {"Abrir", "Open"},
        {"Bake SLI → .sco", "Bake SLI → .sco"},
        {"Bing API key", "Bing API key"},
        {"Cancelar##sco_pick", "Cancel##sco_pick"},
        {"Aceptar##sco_pick", "OK##sco_pick"},
        {"Carpeta…", "Folder…"},
        {"Click a path in the viewport to paint the selected rule (OMSI).", "Click a path in the viewport to paint the selected rule (OMSI)."},
        {"Con N: colocar un .sco distinto cada vez (solo objetos).", "With N: place a different .sco each time (objects only)."},
        {"DEM", "DEM"},
        {"DTM", "DTM"},
        {"Dibuja con el mouse sobre el terreno; al soltar aplica la capa.", "Draw with the mouse on the terrain; release to apply the layer."},
        {"Entrypoints…", "Entrypoints…"},
        {"Expandir panel", "Expand panel"},
        {"Expandir Step", "Expand Step"},
        {"FBX bake presente", "FBX bake present"},
        {"Google API key", "Google API key"},
        {"Instancias##obj", "Instances##obj"},
        {"Instancias##spl", "Instances##spl"},
        {"Lazo (capa)", "Lasso (layer)"},
        {"Lista entera A-Z, o la misma lista agrupada por [groups].", "Full A-Z list, or the same list grouped by [groups]."},
        {"Listas", "Lists"},
        {"MapTiler key", "MapTiler key"},
        {"Mesh .o3d", "Mesh .o3d"},
        {"Minimizar panel", "Minimize panel"},
        {"Minimizar Step", "Minimize Step"},
        {"nombre DFF", "DFF name"},
        {"nombre preset", "preset name"},
        {"numbers of cuts", "number of cuts"},
        {"O3D bake presente — Replace disponible", "O3D bake present — Replace available"},
        {"Oculta la malla visual de splines con [onlyeditor]; los paths siguen activos.", "Hides the visual mesh of [onlyeditor] splines; paths stay active."},
        {"Ocultar splines onlyeditor", "Hide [onlyeditor] splines"},
        {"Pick .o3d: hacé click en un objeto con [path] en el viewport y luego 'Aceptar'.", "Pick .o3d: click an object with [path] in the viewport then 'OK'."},
        {"pulsá una tecla…", "press a key…"},
        {"Replace tile to .sco", "Replace tile with .sco"},
        {"Restaurar altura", "Restore height"},
        {"Restaurar rotacion", "Restore rotation"},
        {"RMB centra la camara. Flecha verde = celda vacia.", "RMB centers the camera. Green arrow = empty cell."},
        {"SetRule case 6: priority 0..255 (128 = neutro). path_index va en la 1a linea del [rule].", "SetRule case 6: priority 0..255 (128 = neutral). path_index goes on the first line of [rule]."},
        {"Spawn OMSI bus", "Spawn OMSI bus"},
        {"Vista 3D", "3D view"},
        {"Visual/CPU: metros (step 50)", "Visual/CPU: meters (step 50)"},
        {"Visual/CPU: sin límite", "Visual/CPU: unlimited"},
        {"ΔH", "ΔH"},
        {"Abajo", "Down"},
        {"Arriba", "Up"},
        {"Agregar a la lista", "Add to list"},
        {"Agregar textura", "Add texture"},
        {"Agregar textura…", "Add texture…"},
        {"Aplicar knife", "Apply knife"},
        {"Asignar a caras sel", "Assign to selected faces"},
        {"Atajos mesh", "Mesh shortcuts"},
        {"Bake .sco", "Bake .sco"},
        {"Bake face", "Bake face"},
        {"Borrar sel", "Delete selection"},
        {"Buscar por nombre...", "Search by name..."},
        {"cara: varias texturas", "face: multiple textures"},
        {"Caras", "Faces"},
        {"Centrar", "Center"},
        {"Cerrar", "Close"},
        {"Cerrar UV", "Close UV"},
        {"Círculo [ON]", "Circle [ON]"},
        {"Círculo C", "Circle C"},
        {"Cortar", "Cut"},
        {"Cortes", "Cuts"},
        {"Der", "Right"},
        {"Desel", "Deselect"},
        {"eje View", "View axis"},
        {"Elegir texturas de:", "Choose textures from:"},
        {"Export", "Export"},
        {"Extrude E", "Extrude E"},
        {"Flip normal", "Flip normal"},
        {"Flip normals", "Flip normals"},
        {"Flip X", "Flip X"},
        {"Flip Y", "Flip Y"},
        {"Geometría", "Geometry"},
        {"Guardar .o3d", "Save .o3d"},
        {"Hover resalta en amarillo, click selecciona (rojo) y lista sus texturas", "Hover highlights yellow, click selects (red) and lists its textures"},
        {"Indexando…", "Indexing…"},
        {"Inset I", "Inset I"},
        {"Izq", "Left"},
        {"Knife  K", "Knife  K"},
        {"Knife [ON]", "Knife [ON]"},
        {"Location", "Location"},
        {"Loop cut  Ctrl+R", "Loop cut  Ctrl+R"},
        {"Loop cut [ON]", "Loop cut [ON]"},
        {"Más  Ctrl++", "More  Ctrl++"},
        {"Menos  Ctrl+-", "Less  Ctrl+-"},
        {"Modo", "Mode"},
        {"Ninguna", "None"},
        {"Nombre bake", "Bake name"},
        {"Off", "Off"},
        {"Pasos", "Steps"},
        {"Pick textura .sco/.sli", "Pick .sco/.sli texture"},
        {"Pick textura [ON]", "Pick texture [ON]"},
        {"Recalc outside", "Recalc outside"},
        {"Redo", "Redo"},
        {"Reload", "Reload"},
        {"Rotation", "Rotation"},
        {"Salir mesh", "Exit mesh"},
        {"Scale", "Scale"},
        {"Selección", "Selection"},
        {"Select", "Select"},
        {"Separar Y", "Split Y"},
        {"sin textura", "no texture"},
        {"sin texturas", "no textures"},
        {"Sin texturas resolubles", "No resolvable textures"},
        {"Snap", "Snap"},
        {"Tex", "Tex"},
        {"Textura / UV", "Texture / UV"},
        {"Todas", "All"},
        {"Transform  (median sel)", "Transform  (median sel)"},
        {"Undo", "Undo"},
        {"UV Cube", "UV Cube"},
        {"UV Editor", "UV Editor"},
        {"UV: seleccioná caras en 3D (Faces)", "UV: select faces in 3D (Faces)"},
        {"Vert", "Vert"},
        {"Vertices", "Vertices"},
        {"Verts", "Verts"},
        {"Weld", "Weld"},
        {"Y split caras  Shift+D dup (edges)", "Y split faces  Shift+D dup (edges)"},
        {"Zoom-", "Zoom-"},
        {"Zoom+", "Zoom+"},
        {"G/R/S  R eje bbox  Ctrl+R 90  Shift+rueda zoom", "G/R/S  R bbox axis  Ctrl+R 90  Shift+wheel zoom"},
        {"Rueda pan UV  Esc cancela G/R/S", "Wheel pan UV  Esc cancels G/R/S"},
        {"V/E/F pick+snap UV  Ctrl G: borde tex", "V/E/F pick+snap UV  Ctrl G: tex edge"},
        {"A sel (UV: solo esta tex)  C circulo", "A select (UV: this tex only)  C circle"},
        {"R/S: Ctrl=paso  X/Y/Z eje", "R/S: Ctrl=step  X/Y/Z axis"},
        // LIT_TABLE_END
    };
    count = sizeof(kTable) / sizeof(kTable[0]);
    return kTable;
}
// UI literals wrapped all over the code (i18n_lit_gen.inc): the literal as written in the source is the key,
// with its Spanish and English text (English-written literals get a Spanish one, Spanish-written an English one).
struct LitEntry3 {
    const char* src;
    const char* es;
    const char* en;
};
inline const LitEntry3* lit_table_gen(std::size_t& count) {
    static const LitEntry3 kTable[] = {
#include "ui/i18n_lit_gen.inc"
    };
    count = sizeof(kTable) / sizeof(kTable[0]);
    return kTable;
}
using LitPair = std::pair<const char*, const char*>; // (es, en)
inline const std::unordered_map<std::string_view, LitPair>& lit_map() {
    // built once: a hash lookup per call (the UI asks thousands of times a frame)
    static const std::unordered_map<std::string_view, LitPair> m = [] {
        std::unordered_map<std::string_view, LitPair> r;
        std::size_t n = 0;
        const LitEntry* a = lit_table(n);
        r.reserve(n + 2048);
        for (std::size_t i = 0; i < n; ++i) r.emplace(a[i].es, LitPair{a[i].es, a[i].en});
        const LitEntry3* g = lit_table_gen(n);
        for (std::size_t i = 0; i < n; ++i) r.insert_or_assign(g[i].src, LitPair{g[i].es, g[i].en});
        return r;
    }();
    return m;
}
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

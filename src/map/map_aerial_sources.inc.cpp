// Part of map_geo_tools.cpp: the servers of aerial photos, the one list every menu and the generator use.

// max_zoom: the closest level each one has photos of in most cities, asked server by server in December 2026 (some
// centres have one more, small towns one less: there the level above is enlarged). At level z a world tile is
// 256 << (z - 16) pixels.
const std::vector<AerialSource>& aerial_sources() {
    static const std::vector<AerialSource> v = {
        // id, max_zoom, key, for whole maps, no official access
        {SatelliteProvider::GoogleMtSatellite, 21, AerialKey::None, true, true},
        {SatelliteProvider::BingAerial, 19, AerialKey::None, true, true},
        {SatelliteProvider::EsriWorldImagery, 19, AerialKey::None, true, false},
        {SatelliteProvider::GcbaAerial2017, 18, AerialKey::None, false, false}, // (only the city of Buenos Aires)
        {SatelliteProvider::OpenStreetMap, 19, AerialKey::None, false, false},  // (streets, not a photo)
        {SatelliteProvider::MapTiler, 20, AerialKey::MapTiler, true, false},
        {SatelliteProvider::GoogleMapTiles, 20, AerialKey::Google, true, false},
        {SatelliteProvider::GoogleStaticMaps, 18, AerialKey::Google, false, false}, // (one picture of 1280 px at most)
        {SatelliteProvider::GcmodsGoogle, 16, AerialKey::Google, false, false},
        {SatelliteProvider::OmsiLinkAerial, 21, AerialKey::Link, false, false},
        {SatelliteProvider::CustomAerialUrl, 21, AerialKey::Link, false, false},
    };
    return v;
}

const AerialSource* aerial_source(const SatelliteProvider p) {
    for (const auto& s : aerial_sources())
        if (s.id == p) return &s;
    return nullptr;
}

SatelliteProvider aerial_or_default(const SatelliteProvider p) { return aerial_source(p) ? p : SatelliteProvider::GoogleMtSatellite; }

int aerial_max_px(const SatelliteProvider p, const double lat, const double tile_m) {
    const auto* s = aerial_source(p);
    const int z = s ? s->max_zoom : 21;
    double px = std::ldexp(256.0, z - 16); // (a tile of a world map: a level 16 square)
    if (tile_m > 1.0) px = tile_m / (156543.03392804097 * std::cos(lat * kPi / 180.0)) * std::ldexp(1.0, z);
    if (p == SatelliteProvider::GoogleStaticMaps)
        while (px > 1280.0) px *= 0.5;
    int out = 256;
    while (out < 8192 && out * 2 <= px * 1.02) out *= 2;
    return out;
}

int aerial_fit_px(const SatelliteProvider p, const int px, const double lat, const double tile_m) { return (std::min)(px, aerial_max_px(p, lat, tile_m)); }

int aerial_max_pos(const SatelliteProvider p, const double lat, const double tile_m) {
    int pos = 0;
    for (const int px = aerial_max_px(p, lat, tile_m); pos < 5 && aerial_resolution_label_px(pos + 1) <= px;) ++pos;
    return pos;
}

std::string aerial_key_of(const EditorGeoSettings& g, const SatelliteProvider p) {
    const auto* s = aerial_source(p);
    if (!s) return {};
    if (s->key == AerialKey::MapTiler) return g.maptiler_api_key;
    if (s->key == AerialKey::Google) return g.google_api_key;
    if (p == SatelliteProvider::OmsiLinkAerial && g.editor_link_aerial.find("service=google") != std::string::npos && !g.google_api_key.empty()) return g.google_api_key;
    if (s->key == AerialKey::Link) return g.bing_api_key;
    return {};
}

std::string clean_aerial_key(const std::string& typed) {
    std::string out;
    for (const char c : typed)
        if (static_cast<unsigned char>(c) > ' ' && c != '"' && c != '\'') out += c;
    return out;
}

// In words, what a server's refusal means. (No address in it: it would carry the key.)
static std::string aerial_refusal(const SatelliteProvider p, const int status) {
    const char* who = satellite_provider_label(p);
    const auto* s = aerial_source(p);
    char b[400];
    if (status == 0) std::snprintf(b, sizeof(b), omsi::ui::i18n::tr_lit("%s: sin conexión con el servidor"), who);
    else if (status == 429) std::snprintf(b, sizeof(b), omsi::ui::i18n::tr_lit("%s: se pasó el límite de descargas; probá más tarde"), who);
    else if ((status == 400 || status == 401 || status == 403) && s && s->key != AerialKey::None)
        std::snprintf(b, sizeof(b), omsi::ui::i18n::tr_lit("%s rechazó la clave (HTTP %d); probala con el botón de al lado"), who, status);
    else if (status == 401 || status == 403) std::snprintf(b, sizeof(b), omsi::ui::i18n::tr_lit("%s no dejó bajar la foto (HTTP %d); elegí otra fuente"), who, status);
    else std::snprintf(b, sizeof(b), omsi::ui::i18n::tr_lit("%s no tiene foto de este lugar"), who);
    return b;
}

static std::string aerial_key_missing(const SatelliteProvider p) {
    char b[300];
    std::snprintf(b, sizeof(b), omsi::ui::i18n::tr_lit("%s pide una clave: cargala en la página Tile, Origen geografico y mapas"), satellite_provider_label(p));
    return b;
}

// Google's Map Tiles API wants a session before the first tile; it serves for two weeks.
static std::string google_tiles_session(const std::string& key, int& status) {
    static std::mutex mu;
    static std::string s_key, s_session;
    static std::chrono::steady_clock::time_point s_at;
    std::lock_guard<std::mutex> lk(mu);
    if (key == s_key && !s_session.empty() && std::chrono::steady_clock::now() - s_at < std::chrono::hours(6)) return s_session;
    const auto r = http::http_post_json(L"https://tile.googleapis.com/v1/createSession?key=" + omsi::utf8_to_wide(key), R"({"mapType":"satellite","language":"en-US","region":"US"})");
    status = r.status;
    if (r.status != 200) return {};
    std::string answer = body_to_string(r.body);
    std::erase_if(answer, [](char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }); // (it comes in lines, with spaces)
    const auto s = json_string_field(answer, "session");
    if (!s || s->empty()) return {};
    s_key = key, s_session = *s, s_at = std::chrono::steady_clock::now();
    return s_session;
}

GeoJobResult test_aerial_key(const AerialKey kind, const std::string& typed) {
    using omsi::ui::i18n::tr_lit;
    GeoJobResult r{};
    const std::string key = clean_aerial_key(typed);
    if (key.empty()) {
        r.message = tr_lit("Pegá primero la clave");
        return r;
    }
    if (std::any_of(key.begin(), key.end(), [](char c) { return !std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_' && c != '.' && c != '!' && c != '~'; })) {
        r.message = tr_lit("Eso no parece una clave: copiala de nuevo, sin nada más");
        return r;
    }
    const auto w = omsi::utf8_to_wide(key);
    const auto say = [&](int status, const char* refused) {
        if (status == 0) r.message = tr_lit("Sin conexión: no se pudo probar");
        else if (status == 429) r.message = tr_lit("La clave existe, pero ya pasó su límite de uso");
        else r.message = std::string(refused) + " (HTTP " + std::to_string(status) + ")";
    };
    if (kind == AerialKey::MapTiler) {
        const auto a = http::http_get(L"https://api.maptiler.com/tiles/satellite-v2/1/0/0.jpg?key=" + w);
        r.ok = a.status == 200 && !a.body.empty();
        if (r.ok) r.message = tr_lit("La clave anda");
        else say(a.status, tr_lit("MapTiler rechazó la clave"));
    } else if (kind == AerialKey::Google) { // (each service is switched on by itself in Google's console)
        int st = 0;
        const auto session = google_tiles_session(key, st);
        bool tiles = false;
        if (!session.empty()) {
            const auto a = http::http_get(L"https://tile.googleapis.com/v1/2dtiles/1/0/0?session=" + omsi::utf8_to_wide(session) + L"&key=" + w);
            st = a.status, tiles = a.status == 200 && !a.body.empty();
        }
        const auto b = http::http_get(L"https://maps.googleapis.com/maps/api/staticmap?maptype=satellite&size=64x64&center=0,0&zoom=1&key=" + w);
        const bool still = b.status == 200 && !b.body.empty();
        r.ok = tiles || still;
        if (tiles && still) r.message = tr_lit("La clave anda: Map Tiles y Static Maps");
        else if (tiles) r.message = tr_lit("La clave anda para Map Tiles; Static Maps no está habilitado en la consola de Google");
        else if (still) r.message = tr_lit("La clave anda para Static Maps; Map Tiles no está habilitado en la consola de Google");
        else say(st ? st : b.status, tr_lit("Google rechazó la clave: revisá que la cuenta tenga facturación y Map Tiles API habilitada"));
    } else {
        const auto a = http::http_get(L"https://dev.virtualearth.net/REST/v1/Imagery/Metadata/Aerial?key=" + w);
        r.ok = a.status == 200 && !a.body.empty();
        if (r.ok) r.message = tr_lit("La clave anda");
        else say(a.status, tr_lit("Bing rechazó la clave: las gratuitas dejaron de andar el 30/06/2025"));
    }
    return r;
}

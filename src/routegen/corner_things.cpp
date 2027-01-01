// See corner_things.hpp.
#include "routegen/corner_things.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <initializer_list>

#include "routegen/route_signs.hpp"

namespace omsi::routegen::corners {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kPass = 1.2, kOffLow = 0.45, kOffTall = 0.6; // free for who walks; off the kerb, what is low and what is tall
constexpr double kHair = 1e-6; // (sidewalks are 3.0 and 3.5 m: what fits to the inch fits)

unsigned mix(std::int64_t a, std::int64_t b = 0) {
    std::uint64_t h = static_cast<std::uint64_t>(a) * 0x9E3779B97F4A7C15ull ^ (static_cast<std::uint64_t>(b) + 0x7F4A7C15ull) * 0xC2B2AE3D27D4EB4Full;
    h = (h ^ (h >> 31)) * 0xBF58476D1CE4E5B9ull;
    h = (h ^ (h >> 29)) * 0x94D049BB133111EBull;
    return static_cast<unsigned>(h ^ (h >> 32));
}
double part(unsigned h, int salt) { return (mix(h, 100 + salt) % 10000) / 10000.0; } // 0..1
bool one_of(const std::string& cc, std::initializer_list<const char*> l) {
    return std::any_of(l.begin(), l.end(), [&](const char* c) { return cc == c; });
}

// The kind of country, as far as its sidewalks go
char region_of(const std::string& cc) {
    if (one_of(cc, {"AR", "UY", "PY"})) return 'p';
    if (cc == "BR") return 'b';
    if (one_of(cc, {"CL", "PE", "BO", "EC", "CO", "VE", "MX", "CR", "PA", "GT", "HN", "SV", "NI", "CU", "DO", "BZ", "HT", "JM", "GY", "SR"})) return 'l';
    if (one_of(cc, {"US", "CA", "PR"})) return 'u';
    if (one_of(cc, {"GB", "IE", "IM", "JE", "GG"})) return 'g';
    if (one_of(cc, {"FR", "BE", "LU", "MC"})) return 'f';
    if (one_of(cc, {"ES", "PT", "AD", "GI"})) return 's';
    if (one_of(cc, {"IT", "SM", "VA", "MT", "CY", "GR"})) return 'i';
    if (one_of(cc, {"DE", "AT", "CH", "LI"})) return 'd';
    if (one_of(cc, {"NL", "SE", "NO", "DK", "FI", "IS", "FO", "GL"})) return 'n';
    if (one_of(cc, {"PL", "CZ", "SK", "HU", "RO", "BG", "SI", "HR", "RS", "BA", "MK", "AL", "ME", "XK", "LT", "LV", "EE", "UA", "BY", "RU", "MD", "KZ", "GE", "AM", "AZ", "KG", "UZ", "TJ", "TM", "MN"})) return 'e';
    if (cc == "JP") return 'j';
    if (one_of(cc, {"KR", "KP"})) return 'k';
    if (cc == "HK" || cc == "MO") return 'h';
    if (cc == "CN" || cc == "TW") return 'c';
    if (one_of(cc, {"TH", "VN", "ID", "PH", "MY", "KH", "LA", "MM", "SG", "BN", "TL"})) return 't';
    if (one_of(cc, {"IN", "BD", "PK", "LK", "NP", "BT", "AF", "MV"})) return 'y';
    if (one_of(cc, {"AU", "NZ", "FJ"})) return 'o';
    if (one_of(cc, {"TR", "IR", "IQ", "SY", "LB", "JO", "IL", "PS", "SA", "AE", "QA", "KW", "BH", "OM", "YE", "EG", "LY", "TN", "DZ", "MA"})) return 'm';
    if (one_of(cc, {"ZA", "NA", "BW", "ZM", "ZW", "MZ", "AO", "TZ", "KE", "UG", "RW", "BI", "CD", "CG", "GA", "CM", "CF", "TD", "SD", "SS", "ET", "ER", "DJ", "SO", "NG", "NE", "ML", "BF", "BJ", "TG", "GH", "CI", "LR", "SL", "GN", "GW",
                    "GM", "SN", "MR", "MG", "MW", "LS", "SZ", "MU", "RE"})) return 'a';
    return 'd';
}

Words words_of(const std::string& cc) {
    if (one_of(cc, {"PT", "BR", "AO", "MZ"})) return {"CARTAS", cc == "BR" ? "JORNAIS E REVISTAS" : "JORNAIS", "TELEFONE", "ÁGUA", "TEATRO", "CONCERTO", "MUSEU", "CIRCO"};
    if (one_of(cc, {"FR", "BE", "LU", "MC", "SN", "CI", "ML", "BF", "BJ", "TG", "CM", "GA", "CG", "CD", "NE", "MG"})) return {"LETTRES", "PRESSE", "TÉLÉPHONE", "EAU", "THÉÂTRE", "CONCERT", "MUSÉE", "CIRQUE"};
    if (one_of(cc, {"IT", "SM", "VA"})) return {"LETTERE", "GIORNALI", "TELEFONO", "ACQUA", "TEATRO", "CONCERTO", "MUSEO", "CIRCO"};
    if (one_of(cc, {"DE", "AT", "CH", "LI"})) return {"BRIEFE", "ZEITUNGEN", "TELEFON", "WASSER", "THEATER", "KONZERT", "MUSEUM", "ZIRKUS"};
    if (cc == "NL") return {"BRIEVEN", "KRANTEN", "TELEFOON", "WATER", "THEATER", "CONCERT", "MUSEUM", "CIRCUS"};
    if (cc == "PL") return {"LISTY", "PRASA", "TELEFON", "WODA", "TEATR", "KONCERT", "MUZEUM", "CYRK"};
    if (one_of(cc, {"CZ", "SK"})) return {cc == "CZ" ? "DOPISY" : "LISTY", cc == "CZ" ? "NOVINY" : "TLAČ", "TELEFON", "VODA", "DIVADLO", "KONCERT", cc == "CZ" ? "MUZEUM" : "MÚZEUM", "CIRKUS"};
    if (cc == "HU") return {"LEVELEK", "ÚJSÁG", "TELEFON", "VÍZ", "SZÍNHÁZ", "KONCERT", "MÚZEUM", "CIRKUSZ"};
    if (one_of(cc, {"RO", "MD"})) return {"SCRISORI", "ZIARE", "TELEFON", "APĂ", "TEATRU", "CONCERT", "MUZEU", "CIRC"};
    if (one_of(cc, {"SE", "DK", "NO"})) return {cc == "DK" ? "BREVE" : "BREV", cc == "SE" ? "TIDNINGAR" : cc == "DK" ? "AVISER" : "AVISER", "TELEFON", "VATTEN", "TEATER", "KONSERT", "MUSEUM", "CIRKUS"};
    if (cc == "FI") return {"KIRJEET", "LEHDET", "PUHELIN", "VESI", "TEATTERI", "KONSERTTI", "MUSEO", "SIRKUS"};
    if (one_of(cc, {"RU", "BY", "KZ", "KG"})) return {"ПИСЬМА", "ПЕЧАТЬ", "ТЕЛЕФОН", "ВОДА", "ТЕАТР", "КОНЦЕРТ", "МУЗЕЙ", "ЦИРК"};
    if (cc == "UA") return {"ЛИСТИ", "ПРЕСА", "ТЕЛЕФОН", "ВОДА", "ТЕАТР", "КОНЦЕРТ", "МУЗЕЙ", "ЦИРК"};
    if (cc == "BG") return {"ПИСМА", "ВЕСТНИЦИ", "ТЕЛЕФОН", "ВОДА", "ТЕАТЪР", "КОНЦЕРТ", "МУЗЕЙ", "ЦИРК"};
    if (one_of(cc, {"RS", "BA", "HR", "ME", "SI", "MK"})) return {"PISMA", "NOVINE", "TELEFON", "VODA", "KAZALIŠTE", "KONCERT", "MUZEJ", "CIRKUS"};
    if (one_of(cc, {"GR", "CY"})) return {"ΓΡΑΜΜΑΤΑ", "ΕΦΗΜΕΡΙΔΕΣ", "ΤΗΛΕΦΩΝΟ", "ΝΕΡΟ", "ΘΕΑΤΡΟ", "ΣΥΝΑΥΛΙΑ", "ΜΟΥΣΕΙΟ", "ΤΣΙΡΚΟ"};
    if (cc == "TR") return {"MEKTUP", "GAZETE", "TELEFON", "SU", "TİYATRO", "KONSER", "MÜZE", "SİRK"};
    if (cc == "JP") return {"郵便", "新聞・雑誌", "電話", "水", "演劇", "音楽会", "美術館", "夏祭り"};
    if (cc == "KR") return {"우편", "신문", "전화", "수도", "연극", "음악회", "박물관", "축제"};
    if (cc == "CN") return {"信筒", "报刊", "公用电话", "水", "话剧", "音乐会", "博物馆", "杂技"};
    if (one_of(cc, {"HK", "TW", "MO"})) return {"郵筒", "報紙雜誌", "電話", "水", "話劇", "音樂會", "博物館", "馬戲"};
    if (one_of(cc, {"EG", "LY", "TN", "DZ", "MA", "SA", "AE", "QA", "KW", "BH", "OM", "YE", "SY", "LB", "JO", "IQ", "PS", "SD"})) return {"بريد", "صحف", "هاتف", "ماء", "مسرح", "حفلة", "متحف", "سيرك"};
    if (cc == "IL") return {"דואר", "עיתונים", "טלפון", "מים", "תיאטרון", "קונצרט", "מוזיאון", "קרקס"};
    if (cc == "IR") return {"پست", "روزنامه", "تلفن", "آب", "تئاتر", "کنسرت", "موزه", "سیرک"};
    if (cc == "TH") return {"จดหมาย", "หนังสือพิมพ์", "โทรศัพท์", "น้ำ", "ละคร", "คอนเสิร์ต", "พิพิธภัณฑ์", "งานวัด"};
    if (cc == "VN") return {"THƯ", "BÁO", "ĐIỆN THOẠI", "NƯỚC", "KỊCH", "HÒA NHẠC", "BẢO TÀNG", "XIẾC"};
    if (cc == "ID" || cc == "MY") return {"SURAT", "KORAN", "TELEPON", "AIR", "TEATER", "KONSER", "MUSEUM", "SIRKUS"};
    if (region_of(cc) == 'p' || region_of(cc) == 'l' || region_of(cc) == 's' || cc == "GQ") return {"CARTAS", cc == "ES" ? "PRENSA" : "DIARIOS Y REVISTAS", "TELÉFONO", "AGUA", "TEATRO", "CONCIERTO", "MUSEO", "CIRCO"};
    return {cc == "US" ? "MAIL" : "LETTERS", cc == "US" || cc == "CA" ? "NEWS" : "NEWSPAPERS", "TELEPHONE", "WATER", "THEATRE", "CONCERT", "MUSEUM", "CIRCUS"};
}

} // namespace

Kit kit_of(const std::string& cc) {
    Kit k;
    k.cc = cc, k.words = words_of(cc);
    const char r = region_of(cc);
    const auto form = [&](Thing t, int shape, Rgb paint) { k.form[static_cast<int>(t)] = {static_cast<signed char>(shape), paint}; };
    const auto rule = [&](Thing t, float houses, float town, float shops, Row row = Row::kerb, bool corner = false, int lo = 0, int hi = 2) {
        k.rules.push_back({t, {0, houses, town, shops}, row, corner, static_cast<signed char>(lo), static_cast<signed char>(hi)});
    };
    using T = Thing;
    const Rgb red{182, 30, 30}, yellow{240, 188, 24}, green{38, 84, 58}, grey{150, 152, 148}, black{34, 35, 38}, steel{150, 153, 156};

    // ---- how they look ----
    form(T::cabinet, 0, r == 'g' || r == 'o' ? Rgb{52, 78, 58} : r == 'f' ? Rgb{196, 188, 166} : r == 'u' ? Rgb{150, 156, 138} : r == 'p' ? Rgb{146, 152, 140} : r == 'i' ? Rgb{168, 168, 158} : r == 'j' ? Rgb{170, 168, 152} :
                        r == 'c' ? Rgb{132, 148, 132} : r == 'n' ? Rgb{96, 112, 100} : Rgb{172, 174, 168});
    form(T::meter_box, 0, r == 'p' ? Rgb{186, 184, 176} : Rgb{176, 178, 172});
    form(T::hydrant, r == 'u' || r == 'l' || r == 'b' || cc == "PH" ? 0 : r == 'f' || r == 's' ? 2 : 1, cc == "CA" || r == 'l' || cc == "KR" ? Rgb{232, 178, 32} : cc == "NL" ? Rgb{40, 80, 140} : Rgb{190, 36, 30});
    form(T::kiosk, r == 'f' || cc == "PT" ? 1 : 0, r == 'p' ? Rgb{58, 78, 66} : r == 'f' ? Rgb{30, 62, 48} : r == 'i' ? Rgb{40, 78, 62} : r == 's' ? Rgb{62, 66, 72} : r == 'b' ? Rgb{168, 172, 176} : r == 'e' ? Rgb{198, 196, 188} : r == 'c' ? Rgb{44, 92, 82} : Rgb{66, 84, 96});
    form(T::ad_column, r == 'f' ? 1 : 0, r == 'f' ? Rgb{32, 66, 50} : r == 's' || r == 'i' ? Rgb{92, 98, 104} : Rgb{178, 176, 168});
    form(T::bollard, r == 'g' || r == 'o' || r == 'h' ? 1 : r == 'f' ? 2 : r == 'd' || r == 'e' ? 3 : r == 'c' || r == 'a' || r == 'y' ? 4 : r == 't' || r == 'l' ? 5 : 0, r == 'f' ? Rgb{74, 58, 50} : r == 'g' || r == 'i' || r == 's' || r == 'p' ? black : steel);
    form(T::poster, 0, r == 'f' || r == 'm' ? Rgb{84, 88, 90} : r == 'p' ? Rgb{60, 62, 66} : Rgb{76, 80, 86});
    form(T::water, r == 'i' ? 1 : 0, r == 'i' ? Rgb{88, 92, 90} : r == 'p' || r == 's' ? Rgb{44, 74, 60} : steel);
    form(T::planter, r == 'c' || r == 't' || r == 'm' || r == 'e' ? 1 : 0, r == 'm' || r == 'i' ? Rgb{172, 120, 92} : Rgb{176, 172, 162});
    form(T::pit, r == 'u' || r == 'f' || r == 's' || r == 'n' || r == 'k' ? 1 : r == 'c' || r == 'h' || r == 'j' ? 3 : r == 'g' || r == 'd' || r == 'e' || r == 'i' || r == 'o' ? 2 : 0, Rgb{182, 178, 168});
    form(T::rail, r == 'c' ? 0 : r == 'j' || r == 'k' ? 1 : 2, r == 'p' ? Rgb{226, 178, 36} : r == 'c' || r == 'j' ? Rgb{222, 224, 222} : steel);
    form(T::pole, r == 'u' || r == 'o' || r == 'p' || r == 'g' ? 0 : r == 'j' ? 1 : 2, r == 'u' || r == 'o' || r == 'p' ? Rgb{122, 104, 84} : Rgb{168, 166, 158});
    form(T::phone, r == 'g' ? 1 : r == 'b' ? 2 : r == 'j' || r == 'd' || r == 'c' ? 3 : 0, r == 'g' ? red : r == 'b' ? Rgb{226, 116, 32} : r == 'p' ? Rgb{40, 84, 128} : r == 'f' || r == 's' ? Rgb{70, 104, 126} : Rgb{120, 126, 130});
    form(T::news_box, 0, Rgb{40, 72, 130});
    form(T::meter, r == 'u' ? 0 : 1, r == 'g' || r == 'o' ? Rgb{54, 58, 64} : Rgb{70, 86, 104});
    form(T::stall, r == 'a' || r == 'y' ? 1 : 0, Rgb{150, 110, 72});
    form(T::parcel, 0, r == 'e' ? Rgb{214, 206, 190} : Rgb{76, 96, 118});
    // the post boxes: 0 a pillar, 1 with a rounded top on four legs, 2 a box on a post, 3 a square one on a foot
    struct Box {
        const char* cc;
        int shape;
        Rgb paint;
    };
    static const Box kBox[] = {{"AR", 0, {176, 30, 28}}, {"UY", 0, {176, 30, 28}}, {"GB", 0, {186, 24, 30}}, {"IM", 0, {186, 24, 30}}, {"JE", 0, {40, 70, 140}}, {"GG", 0, {40, 80, 150}}, {"IE", 0, {24, 108, 70}}, {"PT", 0, {190, 30, 32}},
                               {"IN", 0, {188, 34, 32}}, {"ZA", 0, {186, 30, 32}}, {"LK", 0, {186, 30, 32}}, {"KE", 0, {186, 30, 32}}, {"CY", 0, {238, 190, 30}}, {"ES", 0, {244, 196, 28}}, {"CN", 0, {28, 96, 62}}, {"HK", 0, {30, 116, 82}}, {"MO", 0, {182, 32, 32}},
                               {"US", 1, {36, 62, 122}}, {"CA", 1, {188, 34, 34}}, {"FR", 2, {244, 196, 28}}, {"BE", 2, {190, 32, 32}}, {"DE", 2, {246, 198, 20}}, {"AT", 2, {246, 198, 20}}, {"CH", 2, {246, 200, 24}}, {"IT", 2, {180, 30, 32}},
                               {"PL", 2, {190, 32, 34}}, {"CZ", 2, {226, 108, 34}}, {"SK", 2, {226, 118, 34}}, {"HU", 2, {190, 32, 34}}, {"SE", 2, {244, 196, 28}}, {"DK", 2, {182, 28, 32}}, {"NO", 2, {190, 30, 34}}, {"FI", 2, {232, 112, 28}},
                               {"NL", 3, {224, 92, 30}}, {"RU", 2, {38, 78, 142}}, {"BY", 2, {38, 78, 142}}, {"UA", 2, {244, 196, 28}}, {"JP", 3, {196, 34, 32}}, {"KR", 3, {196, 34, 32}}, {"TW", 3, {186, 32, 32}}, {"AU", 3, {196, 32, 34}}, {"NZ", 3, {190, 32, 34}},
                               {"SG", 3, {214, 214, 210}}, {"TH", 3, {196, 34, 32}}, {"MY", 3, {190, 32, 34}}, {"BR", 3, {238, 190, 30}}, {"TR", 2, {244, 196, 28}}, {"GR", 2, {244, 196, 28}}};
    form(T::post_box, 2, yellow);
    for (const auto& b : kBox)
        if (cc == b.cc) form(T::post_box, b.shape, b.paint);

    // ---- how many there are, metres of sidewalk to one: among houses, in a town, among shops ----
    rule(T::lid, 120, 90, 80, Row::road);
    rule(T::patch, 210, 170, 190, Row::road, false, 0, 1);
    rule(T::drain, 60, 50, 50, Row::road, true);
    switch (r) {
    case 'p': // Argentina and its neighbours
        rule(T::kiosk, 0, 520, 190, Row::kerb, true), rule(T::poster, 0, 260, 115), rule(T::cabinet, 280, 170, 140, Row::wall), rule(T::meter_box, 200, 150, 150, Row::wall);
        rule(T::planter, 0, 0, 105), rule(T::bike_rack, 0, 420, 170), rule(T::cover, 38, 22, 17, Row::any), rule(T::phone, 0, 1100, 620, Row::kerb, true), rule(T::bollard, 0, 0, 260, Row::kerb, true), rule(T::post_box, 0, 0, 1300, Row::kerb, true);
        k.lamp_box = 0.4f, k.wires = 1, k.rails = 1;
        break;
    case 'b':
        rule(T::kiosk, 0, 480, 200, Row::kerb, true), rule(T::phone, 520, 320, 220, Row::kerb, true), rule(T::poster, 0, 300, 140), rule(T::cabinet, 0, 220, 170, Row::wall), rule(T::stall, 0, 0, 240), rule(T::scooters, 0, 280, 130);
        rule(T::planter, 0, 0, 150), rule(T::cover, 46, 24, 18, Row::any), rule(T::bollard, 0, 0, 200, Row::kerb, true), rule(T::post_box, 0, 900, 500);
        k.lamp_box = 0.2f, k.wires = 2;
        break;
    case 'l':
        rule(T::stall, 0, 240, 105), rule(T::kiosk, 0, 700, 280, Row::kerb, true), rule(T::phone, 0, 680, 420, Row::kerb, true), rule(T::poster, 0, 340, 160), rule(T::cabinet, 320, 220, 170, Row::wall), rule(T::meter_box, 220, 170, 170, Row::wall);
        rule(T::cover, 44, 24, 18, Row::any), rule(T::bollard, 0, 260, 130, Row::kerb, true), rule(T::planter, 0, 0, 150), rule(T::hydrant, 420, 300, 260, Row::kerb, true);
        k.lamp_box = 0.25f, k.wires = 2;
        break;
    case 'u': // the United States, Canada
        rule(T::hydrant, 150, 115, 100, Row::kerb, true), rule(T::news_box, 0, 430, 170, Row::kerb, true), rule(T::post_box, 720, 380, 250, Row::kerb, true), rule(T::meter, 0, 34, 15), rule(T::cabinet, 420, 280, 240);
        rule(T::bike_rack, 0, 260, 115), rule(T::planter, 0, 0, 120), rule(T::cover, 60, 30, 22, Row::any), rule(T::ad_column, 0, 0, 900, Row::kerb, true);
        k.lamp_box = 0.1f, k.wires = 1;
        break;
    case 'g': // Britain, Ireland
        rule(T::post_box, 520, 380, 260, Row::kerb, true), rule(T::phone, 0, 720, 430, Row::kerb, true), rule(T::cabinet, 240, 170, 140, Row::wall), rule(T::bollard, 0, 170, 75, Row::kerb, true), rule(T::bike_rack, 0, 280, 110);
        rule(T::meter, 0, 280, 160), rule(T::poster, 0, 420, 190), rule(T::planter, 0, 0, 230), rule(T::cover, 30, 20, 15, Row::any), rule(T::meter_box, 420, 300, 280, Row::wall);
        k.lamp_box = 0.05f;
        break;
    case 'f': // France, Belgium
        rule(T::ad_column, 0, 540, 230, Row::kerb, true), rule(T::kiosk, 0, 950, 330, Row::kerb, true), rule(T::bollard, 0, 95, 45, Row::kerb, true), rule(T::poster, 0, 270, 130), rule(T::cabinet, 230, 160, 140, Row::wall), rule(T::bike_rack, 0, 200, 95);
        rule(T::meter, 0, 230, 140), rule(T::post_box, 460, 330, 240, Row::kerb, true), rule(T::hydrant, 420, 280, 230, Row::kerb, true), rule(T::planter, 0, 0, 150), rule(T::cover, 44, 24, 17, Row::any);
        k.lamp_box = 0.05f;
        break;
    case 's': // Spain, Portugal
        rule(T::kiosk, 0, 620, 240, Row::kerb, true), rule(T::ad_column, 0, 700, 300, Row::kerb, true), rule(T::poster, 0, 230, 115), rule(T::bollard, 0, 120, 55, Row::kerb, true), rule(T::scooters, 0, 230, 110), rule(T::bike_rack, 0, 300, 140);
        rule(T::cabinet, 0, 190, 160, Row::wall), rule(T::meter, 0, 240, 150), rule(T::post_box, 0, 380, 260, Row::kerb, true), rule(T::planter, 0, 240, 120), rule(T::cover, 40, 20, 15, Row::any), rule(T::hydrant, 0, 480, 400, Row::kerb, true);
        k.lamp_box = 0.05f;
        break;
    case 'i': // Italy, Greece
        rule(T::kiosk, 0, 640, 260, Row::kerb, true), rule(T::poster, 0, 280, 140), rule(T::bollard, 0, 120, 60, Row::kerb, true), rule(T::scooters, 0, 170, 80), rule(T::bike_rack, 0, 320, 150), rule(T::cabinet, 280, 170, 140, Row::wall);
        rule(T::meter, 0, 260, 160), rule(T::post_box, 0, 420, 280, Row::kerb, true), rule(T::planter, 0, 260, 110), rule(T::cover, 44, 22, 16, Row::any), rule(T::water, 0, 1100, 700, Row::kerb, true), rule(T::ad_column, 0, 0, 700, Row::kerb, true);
        break;
    case 'n': // the Netherlands, Scandinavia
        rule(T::bike_rack, 320, 90, 48), rule(T::cabinet, 230, 170, 160, Row::wall), rule(T::post_box, 620, 420, 300, Row::kerb, true), rule(T::poster, 0, 330, 170), rule(T::planter, 0, 300, 140), rule(T::bollard, 0, 230, 90, Row::kerb, true);
        rule(T::meter, 0, 280, 170), rule(T::cover, 60, 30, 22, Row::any), rule(T::ad_column, 0, 0, 640, Row::kerb, true);
        break;
    case 'e': // Poland to Russia
        rule(T::ad_column, 0, 620, 300, Row::kerb, true), rule(T::kiosk, 0, 480, 220, Row::kerb, true), rule(T::cabinet, 280, 190, 160, Row::wall), rule(T::bollard, 0, 160, 75, Row::kerb, true), rule(T::bike_rack, 0, 320, 150), rule(T::planter, 0, 280, 130);
        rule(T::poster, 0, 300, 150), rule(T::hydrant, 460, 340, 300, Row::kerb, true), rule(T::post_box, 0, 560, 380, Row::kerb, true), rule(T::cover, 50, 26, 20, Row::any), rule(T::meter, 0, 420, 220);
        k.wires = one_of(cc, {"RU", "UA", "BY", "RO", "BG", "MD", "GE", "AM", "AZ", "KZ", "KG", "UZ", "TJ", "TM", "MN", "RS", "AL"}) ? 1 : 0;
        break;
    case 'j': // Japan
        rule(T::vending, 170, 90, 62, Row::wall), rule(T::cabinet, 0, 230, 120), rule(T::post_box, 520, 330, 230, Row::kerb, true), rule(T::bikes, 0, 190, 85), rule(T::bollard, 0, 210, 110, Row::kerb, true), rule(T::phone, 0, 1100, 800, Row::kerb, true);
        rule(T::cover, 44, 26, 20, Row::any), rule(T::planter, 0, 0, 170);
        k.wires = 2, k.rails = 2;
        break;
    case 'k': // Korea
        rule(T::cabinet, 320, 200, 120), rule(T::bollard, 0, 130, 65, Row::kerb, true), rule(T::poster, 0, 300, 160), rule(T::post_box, 0, 640, 420, Row::kerb, true), rule(T::vending, 0, 420, 240, Row::wall), rule(T::scooters, 0, 260, 130), rule(T::bikes, 0, 380, 200);
        rule(T::planter, 0, 260, 130), rule(T::hydrant, 0, 340, 300, Row::kerb, true), rule(T::cover, 50, 26, 20, Row::any), rule(T::stall, 0, 0, 260);
        k.wires = 2, k.rails = 2;
        break;
    case 'c': // China
        rule(T::scooters, 260, 95, 50), rule(T::bikes, 0, 120, 60), rule(T::cabinet, 260, 160, 125), rule(T::bollard, 0, 130, 65, Row::kerb, true), rule(T::poster, 0, 250, 135), rule(T::planter, 0, 260, 130), rule(T::kiosk, 0, 950, 430, Row::kerb, true);
        rule(T::hydrant, 380, 300, 260, Row::kerb, true), rule(T::post_box, 0, 0, 700, Row::kerb, true), rule(T::cover, 46, 24, 18, Row::any), rule(T::parcel, 0, 700, 600, Row::wall), rule(T::phone, 0, 0, 900, Row::kerb, true);
        k.rails = 2;
        break;
    case 'h': // Hong Kong (its railings are route_map_gen_hongkong.inc.cpp's)
        rule(T::cabinet, 260, 150, 120, Row::wall), rule(T::bollard, 0, 180, 90, Row::kerb, true), rule(T::post_box, 0, 520, 380, Row::kerb, true), rule(T::hydrant, 320, 230, 200, Row::kerb, true), rule(T::cover, 44, 22, 16, Row::any), rule(T::stall, 0, 0, 260), rule(T::phone, 0, 700, 520, Row::kerb, true);
        break;
    case 't': // south-east Asia
        rule(T::scooters, 150, 64, 36), rule(T::stall, 280, 130, 64), rule(T::cabinet, 0, 220, 170, Row::wall), rule(T::planter, 170, 110, 85), rule(T::poster, 0, 420, 220), rule(T::cover, 50, 26, 20, Row::any), rule(T::hydrant, 0, 420, 360, Row::kerb, true);
        k.wires = 2;
        break;
    case 'y': // India and its neighbours
        rule(T::stall, 230, 115, 58), rule(T::scooters, 180, 76, 42), rule(T::cabinet, 340, 210, 160, Row::wall), rule(T::cover, 70, 36, 28, Row::any), rule(T::post_box, 0, 900, 600, Row::kerb, true), rule(T::bollard, 0, 300, 160, Row::kerb, true), rule(T::poster, 0, 0, 340);
        k.wires = 2;
        break;
    case 'a': // Africa
        rule(T::stall, 190, 105, 58), rule(T::poster, 0, 480, 260), rule(T::cabinet, 0, 340, 260, Row::wall), rule(T::cover, 80, 40, 30, Row::any), rule(T::bollard, 0, 320, 170, Row::kerb, true);
        if (one_of(cc, {"BF", "BJ", "TG", "ML", "NE", "CI", "NG", "UG", "RW", "KE", "CM"})) rule(T::scooters, 260, 110, 64);
        k.wires = 2;
        break;
    case 'm': // from Turkey to Morocco
        rule(T::planter, 0, 170, 90), rule(T::stall, 0, 320, 150), rule(T::kiosk, 0, 720, 340, Row::kerb, true), rule(T::poster, 0, 320, 160), rule(T::bollard, 0, 210, 100, Row::kerb, true), rule(T::cabinet, 320, 210, 170, Row::wall), rule(T::cover, 56, 30, 22, Row::any);
        if (one_of(cc, {"MA", "TN", "DZ", "SY", "IR", "TR"})) rule(T::scooters, 0, 260, 140);
        k.wires = one_of(cc, {"AE", "QA", "KW", "BH", "SA", "IL"}) ? 0 : 1;
        break;
    case 'o': // Australia, New Zealand
        rule(T::cabinet, 320, 240, 210), rule(T::post_box, 700, 420, 280, Row::kerb, true), rule(T::poster, 0, 380, 190), rule(T::bike_rack, 0, 260, 120), rule(T::bollard, 0, 220, 95, Row::kerb, true), rule(T::meter, 0, 230, 120), rule(T::planter, 0, 0, 170), rule(T::cover, 60, 30, 22, Row::any);
        k.wires = 1;
        break;
    default: // Germany, Austria, Switzerland, and who is not known
        rule(T::ad_column, 0, 480, 240, Row::kerb, true), rule(T::cabinet, 210, 145, 125, Row::wall), rule(T::bike_rack, 0, 170, 80), rule(T::post_box, 540, 370, 270, Row::kerb, true), rule(T::meter, 0, 230, 140), rule(T::bollard, 0, 260, 115, Row::kerb, true);
        rule(T::poster, 0, 420, 200), rule(T::planter, 0, 0, 170), rule(T::cover, 60, 30, 22, Row::any), rule(T::hydrant, 0, 900, 900, Row::kerb, true), rule(T::phone, 0, 1400, 900, Row::kerb, true);
    }
    return k;
}

// ---- how much room they take ----

namespace {
constexpr double kLong = 1.8, kWide = 0.6; // a bike, a scooter
double step_of(const ThingAt& t) { // from one to the next in a row
    switch (t.what) {
    case Thing::bollard: return t.shape == 4 ? 1.35 : 1.6;
    case Thing::vending: return 1.02;
    case Thing::news_box: return 0.52;
    case Thing::scooters:
    case Thing::bikes:
    case Thing::docks:
    case Thing::bike_rack: {
        const double a = t.turn * kPi / 180, w = t.what == Thing::bikes ? 0.52 : t.what == Thing::scooters ? 0.72 : 0.86;
        return t.turn < 10 ? 2.05 : w / std::sin(a);
    }
    default: return 1;
    }
}
} // namespace

Extent extent_of(const ThingAt& t) {
    const auto row = [&](double half, double deep, bool tall = false, bool solid = false) { return Extent{half + (t.n - 1) * step_of(t) / 2, deep, tall, solid}; };
    switch (t.what) {
    case Thing::post_box: return t.shape == 1 ? Extent{0.28, 0.28} : t.shape == 0 ? Extent{0.27, 0.27} : Extent{0.25, 0.22};
    case Thing::phone: return t.shape == 1 || t.shape == 3 ? Extent{0.48, 0.48, true, true} : Extent{0.42, 0.4, true};
    case Thing::bike_rack:
    case Thing::scooters:
    case Thing::docks:
    case Thing::bikes: {
        const double a = t.turn * kPi / 180;
        return row((kLong * std::cos(a) + kWide * std::sin(a)) / 2, (kLong * std::sin(a) + kWide * std::cos(a)) / 2);
    }
    case Thing::charger: return {0.25, 0.18, true};
    case Thing::hydrant: return {0.2, 0.18};
    case Thing::cabinet: return t.shape == 1 ? Extent{0.42, 0.18, false, true} : Extent{0.64, 0.2, false, true};
    case Thing::meter_box: return {0.27, 0.14, false, true};
    case Thing::bollard: return row(0.16, t.shape == 4 ? 0.22 : 0.12);
    case Thing::ad_column: return {0.6, 0.6, true, true}; // (this and the kiosk: what goes on a sidewalk of 3 m)
    case Thing::poster: return t.turn > 45 ? Extent{0.12, 0.66, true} : Extent{0.66, 0.12, true};
    case Thing::billboard: return {2.1, 0.25, true};
    case Thing::vending: return row(0.5, 0.38, true, true);
    case Thing::water: return {0.24, 0.24};
    case Thing::clock: return {0.4, 0.12, true};
    case Thing::taxi: return {0.32, 0.08, true};
    case Thing::kiosk: return t.shape == 1 ? Extent{1.5, 0.6, true, true} : Extent{1.6, 0.6, true, true};
    case Thing::meter: return t.shape == 0 ? Extent{0.1, 0.08} : Extent{0.2, 0.16, true};
    case Thing::planter: return t.shape == 0 ? Extent{0.45, 0.45} : Extent{0.7, 0.3};
    case Thing::picnic: return {0.95, 0.8};
    case Thing::news_box: return row(0.25, 0.22);
    case Thing::stall: return {1.1, 0.6};
    case Thing::parcel: return {1.4, 0.28, true, true};
    case Thing::cover: return t.shape == 1 ? Extent{0.45, 0.3} : Extent{0.31, 0.31};
    case Thing::drain: return {0.35, 0.2};
    case Thing::lid: return t.shape == 1 ? Extent{0.62, 0.4} : Extent{0.33, 0.33};
    case Thing::patch: return t.shape == 1 ? Extent{0.35, 1.2} : Extent{1.3, 0.75};
    default: return {0.2, 0.2};
    }
}

bool narrows(const ThingAt& t, V2d d, V2d v, double r) {
    const Extent x = extent_of(t);
    const V2d f = norm(t.face), q = right_of(f);
    const double along = std::fabs(dot(q, d)) * x.half + std::fabs(dot(f, d)) * x.deep, across = std::fabs(cross(q, d)) * x.half + std::fabs(cross(f, d)) * x.deep;
    return std::fabs(dot(v, d)) < along + r && std::fabs(cross(d, v)) - across - r < kPass - kHair;
}

bool hides_light(const ThingAt& t, V2d looks, V2d v) {
    const Extent x = extent_of(t);
    const double before = dot(v, looks);
    return x.tall && before > -0.5 && before < 12 && std::fabs(cross(looks, v)) < (std::max)(x.half, x.deep) + 0.8;
}

// ---- where the rules put them ----

std::vector<ThingAt> along(const Edge& e, const Kit& k, const Life& life, bool lights_a, bool lights_b, bool left) {
    std::vector<ThingAt> out;
    if (e.inner || e.old || e.pieces.empty() || e.length < 9 || e.cls.bike || e.cls.foot || e.cls.bus_lane || e.cls.rank >= 3) return out;
    const unsigned own = e.osm.empty() ? mix(e.way, 7) : mix(e.osm.front(), e.osm.back());
    int number = 0;
    for (const Rule& r : k.rules) {
        ++number;
        if (e.cls.rank < r.lo || e.cls.rank > r.hi) continue;
        for (const int side : {-1, 1}) {
            const unsigned h = mix(own, number * 4 + side);
            ThingAt t;
            t.what = r.what, t.shape = k.of(r.what).shape, t.side = side, t.row = r.row;
            if (r.row == Row::road) {
                if (e.cls.surf != 0 && r.what != Thing::drain) continue;
                if (e.cls.surf == 3) continue;
                if (side < 0 && r.what != Thing::drain) continue; // (the carriageway is one)
            } else if ((side < 0 ? e.cls.side_l_dm : e.cls.side_r_dm) < 15) continue;
            if (r.what == Thing::meter && t.shape == 0 && (side < 0 ? e.cls.park_l_dm : e.cls.park_r_dm) < 18) continue; // (one at each parking place)
            const auto add = [&](double s, unsigned seed) {
                const int at = life(s, side);
                t.s = s, t.seed = seed, t.n = 1, t.turn = 0, t.x = part(seed, 1), t.shape = k.of(r.what).shape;
                switch (r.what) {
                case Thing::bollard: t.n = 3 + static_cast<int>(seed % 4); break;
                case Thing::scooters: t.n = (at >= 3 ? 5 : 3) + static_cast<int>(seed % 6); break;
                case Thing::bikes: t.n = (at >= 3 ? 6 : 4) + static_cast<int>(seed % 7); break;
                case Thing::vending: t.n = 1 + static_cast<int>(seed % 3) * (at >= 2 ? 1 : 0); break;
                case Thing::news_box: t.n = 2 + static_cast<int>(seed % 3); break;
                case Thing::bike_rack: t.n = 2 + static_cast<int>(seed % 3) + (at >= 3 ? 1 : 0); break;
                case Thing::cabinet: t.shape = static_cast<signed char>(seed % 5 < 2 ? 1 : 0); break;
                case Thing::cover: t.shape = static_cast<signed char>(seed % 10 < 3 ? 0 : seed % 10 < 6 ? 1 : seed % 10 < 8 ? 2 : 3); break;
                case Thing::lid: t.shape = static_cast<signed char>(seed % 10 < 6 ? 0 : seed % 10 < 8 ? 1 : 2); break;
                case Thing::patch: t.shape = static_cast<signed char>(seed % 3 == 0 ? 1 : 0); break;
                default: break;
                }
                if (r.what == Thing::poster) t.turn = (side < 0 ? e.cls.side_l_dm : e.cls.side_r_dm) >= 33 ? 90 : 0; // (it looks to who drives, where that leaves room)
                if (r.row == Row::road) {
                    if (r.what == Thing::drain) t.x = side * (e.cls.road_half() - 0.28);
                    else { // in one of its lanes, off the lines between them
                        std::vector<SliLane> v;
                        for (const auto& l : lanes_of(e.cls, left))
                            if (l.typ == 0) v.push_back(l);
                        if (v.empty()) return;
                        const auto& l = v[seed % v.size()];
                        const double free_ = (std::max)(0.0, l.w / 2 - extent_of(t).deep - 0.25);
                        t.x = l.x + (part(seed, 2) * 2 - 1) * free_;
                    }
                }
                if (extent_of(t).tall) { // not before the lights: who comes to them drives on the one side
                    const int comes = left ? -1 : 1;
                    if (lights_b && side == comes && s > e.length - 12) return;
                    if (lights_a && side == -comes && s < 12) return;
                }
                if (seat(e, t, 0)) out.push_back(t);
            };
            if (r.corner) {
                for (const bool b : {false, true}) {
                    if ((b ? e.b : e.a) < 0) continue;
                    const unsigned q = mix(h, b ? 3 : 2);
                    const Extent x = extent_of(t);
                    const double from = (r.what == Thing::drain ? 0.6 : 2.6) + x.half + part(q, 3) * (r.what == Thing::drain ? 1.2 : 4.5) + (x.tall && (b ? lights_b : lights_a) && side == (b == left ? -1 : 1) ? 10.5 : 0.0);
                    if (from > e.length * 0.5) continue;
                    const double s = b ? e.length - from : from, every = r.every[(std::clamp)(life(s, side), 0, 3)];
                    if (every > 0 && part(q, 4) < e.length * 0.5 / every) add(s, q);
                }
                continue;
            }
            double due = part(h, 5);
            int n = 0;
            for (double s = 3; s < e.length - 3; s += 1) {
                const double every = r.every[(std::clamp)(life(s, side), 0, 3)];
                if (every <= 0) continue;
                due += 1 / every;
                if (due < 1) continue;
                due -= 1;
                add(s, mix(h, 10 + n++));
            }
        }
    }
    return out;
}

bool seat(const Edge& e, ThingAt& t, double by) {
    const double s = t.s + by;
    const double wide = 0.1 * (t.side < 0 ? e.cls.side_l_dm : e.cls.side_r_dm);
    if (t.what == Thing::scooters || t.what == Thing::bikes || t.what == Thing::bike_rack || t.what == Thing::docks) { // as steep to the kerb as there is room for
        const double room = wide - kOffLow - kPass;
        t.turn = room >= 1.85 - kHair ? 90 : room >= 1.62 - kHair ? 40 : 0;
        if (t.turn < 10) t.n = (std::min)(t.n, 3);
    }
    if (t.what == Thing::poster && t.turn > 45 && wide < kOffTall + 2 * 0.66 + kPass - kHair) t.turn = 0;
    const Extent x = extent_of(t);
    if (s < x.half + 0.5 || s > e.length - x.half - 0.5) return false;
    const OnStreet at = on_street(e, s);
    if (at.kind != 0) return false;
    const V2d right = right_of(at.d);
    const double slope = (on_street(e, (std::min)(s + 1.5, e.length)).z - on_street(e, (std::max)(s - 1.5, 0.0)).z) / ((std::min)(s + 1.5, e.length) - (std::max)(s - 1.5, 0.0));
    double off = 0;
    if (t.row == Row::road) {
        t.p = at.p + right * t.x, t.face = t.what == Thing::drain ? right * (t.x < 0 ? 1.0 : -1.0) : right, t.z = at.z + 0.10;
    } else {
        const V2d out = right * static_cast<double>(t.side);
        if (t.row == Row::kerb) {
            off = (x.tall ? kOffTall : kOffLow) + x.deep;
            if (wide - off - x.deep < kPass - kHair) return false;
        } else if (t.row == Row::wall) {
            off = wide - 0.08 - x.deep;
            if (off - x.deep < kPass + kOffLow - kHair) return false;
        } else {
            const double lo = 0.5 + x.deep, hi = wide - 0.35 - x.deep;
            if (hi < lo) return false;
            off = lo + (hi - lo) * t.x;
        }
        t.p = at.p + out * (e.cls.road_half() + off), t.z = at.z + 0.25;
        // who walks reads them; what stands at a wall looks to the street, what is for who drives along it
        t.face = t.row == Row::wall || t.what == Thing::hydrant || t.what == Thing::stall ? out * -1.0 : out;
        if ((t.what == Thing::poster && t.turn > 45) || t.what == Thing::clock || t.what == Thing::taxi) t.face = at.d;
        // (in a bend what is long would reach over the kerb)
        if (x.half > 0.6)
            for (const double q : {-x.half, x.half}) {
                const OnStreet o = on_street(e, (std::clamp)(s + q, 0.0, e.length));
                if (std::fabs(dot(o.p - at.p, right)) > 0.18) return false;
            }
    }
    t.rise = slope * dot(right_of(t.face), at.d);
    t.s = s;
    return true;
}

double usual_count(const Rule& r, const std::vector<std::pair<int, double>>& metres) {
    double n = 0;
    for (const auto& [life, m] : metres)
        if (const double every = r.every[(std::clamp)(life, 0, 3)]; every > 0) n += m / every;
    return n;
}

// ---- the mapped ones ----

Told told_by(const Tags& t, const Kit& k) {
    Told o;
    const std::string &am = tag(t, "amenity"), &man = tag(t, "man_made"), &bar = tag(t, "barrier"), &ad = tag(t, "advertising"), &shop = tag(t, "shop");
    const auto many = [&](const char* key, int per, int lo, int hi, int none) {
        const int c = std::atoi(tag(t, key).c_str());
        return c > 0 ? (std::clamp)((c + per - 1) / per, lo, hi) : none;
    };
    const auto is = [&](Thing w, int shape = -1, int n = 1) { o.what = w, o.shape = static_cast<signed char>(shape), o.n = n; };
    const std::string &indoor = tag(t, "indoor"), &level = tag(t, "level");
    if ((!indoor.empty() && indoor != "no") || (!level.empty() && std::atof(level.c_str()) < 0) || tag(t, "location") == "underground" || tag(t, "disused") == "yes") return o;
    if (am == "post_box") {
        if (tag(t, "post_box:type") != "wall" && tag(t, "support") != "wall") is(Thing::post_box);
    } else if (am == "telephone") is(Thing::phone, tag(t, "covered") == "no" || tag(t, "booth") == "no" ? (k.of(Thing::phone).shape == 2 ? 2 : 0) : -1);
    else if (am == "bicycle_parking") {
        const std::string& how = tag(t, "bicycle_parking");
        if (how != "building" && how != "shed" && how != "lockers" && how != "wall_loops" && how != "handlebar_holder") is(Thing::bike_rack, -1, many("capacity", 2, 1, 8, 3));
    } else if (am == "bicycle_rental") is(Thing::docks, -1, many("capacity", 2, 3, 10, 6));
    else if (am == "motorcycle_parking") is(Thing::scooters, -1, many("capacity", 1, 2, 10, 6));
    else if (am == "charging_station") is(Thing::charger, -1, 1);
    else if (am == "drinking_water") is(Thing::water);
    else if (am == "clock") {
        if (tag(t, "support").find("wall") == std::string::npos && tag(t, "display") != "sundial") is(Thing::clock);
    } else if (am == "taxi") is(Thing::taxi);
    else if (am == "parcel_locker") is(Thing::parcel);
    else if (am == "parking_meter") is(Thing::meter, -1);
    else if (am == "vending_machine") {
        const std::string& what = tag(t, "vending");
        if (what.find("parking") != std::string::npos || what.find("public_transport") != std::string::npos) is(Thing::meter, 1);
        else if (what.find("newspaper") != std::string::npos) is(Thing::news_box);
        else if (what.find("parcel") != std::string::npos) is(Thing::parcel);
        else if (what.empty() || what.find("drinks") != std::string::npos || what.find("sweets") != std::string::npos || what.find("food") != std::string::npos || what.find("coffee") != std::string::npos || what.find("ice") != std::string::npos) is(Thing::vending);
    } else if (tag(t, "emergency") == "fire_hydrant") {
        const std::string& how = tag(t, "fire_hydrant:type");
        if (how == "underground") is(Thing::cover, 2);
        else if (how != "wall" && how != "pipe" && how != "pond") is(Thing::hydrant);
    } else if (man == "street_cabinet") is(Thing::cabinet, std::atof(tag(t, "width").c_str()) >= 0.9 ? 0 : 1);
    else if (man == "planter" || bar == "planter") is(Thing::planter);
    else if (man == "manhole" || !tag(t, "manhole").empty()) is(Thing::cover, tag(t, "manhole") == "telecom" ? 1 : tag(t, "manhole") == "water" ? 2 : 0);
    else if (bar == "bollard") is(Thing::bollard);
    else if (ad == "column") is(Thing::ad_column);
    else if (ad == "poster_box" || ad == "screen" || ad == "totem") is(Thing::poster);
    else if (ad == "billboard") {
        if (tag(t, "support").find("wall") == std::string::npos) is(Thing::billboard);
    } else if (tag(t, "leisure") == "picnic_table") is(Thing::picnic);
    else if (shop == "kiosk" || shop == "newsagent") is(Thing::kiosk);
    const std::string& way = tag(t, "direction");
    if (!way.empty() && (std::isdigit(static_cast<unsigned char>(way[0])) || way[0] == '.')) o.looks = std::fmod(std::atof(way.c_str()), 360.0);
    else if (!way.empty()) {
        static const char* kWinds[] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE", "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
        for (int i = 0; i < 16; ++i)
            if (way == kWinds[i]) o.looks = i * 22.5;
    }
    return o;
}

std::string question(const std::string& x) {
    return "node[amenity~\"^(post_box|telephone|bicycle_parking|charging_station|vending_machine|drinking_water|clock|taxi|bicycle_rental|parcel_locker|motorcycle_parking|parking_meter)$\"]" + x + ";node[emergency=fire_hydrant]" + x +
           ";node[man_made~\"^(street_cabinet|manhole|planter)$\"]" + x + ";node[barrier~\"^(bollard|planter)$\"]" + x + ";node[advertising~\"^(column|billboard|poster_box|totem|screen)$\"]" + x + ";node[leisure=picnic_table]" + x + ";node[manhole]" + x +
           ";node[shop~\"^(kiosk|newsagent)$\"]" + x + ";way[amenity~\"^(bicycle_parking|bicycle_rental|motorcycle_parking)$\"]" + x + ";";
}

// ---- railings ----

std::vector<std::pair<double, double>> rail_runs(double length, double end_a, double end_b, std::vector<std::pair<double, double>> keep) {
    std::vector<std::pair<double, double>> out;
    std::sort(keep.begin(), keep.end());
    double at = end_a;
    const double end = length - end_b;
    const auto run = [&](double to) {
        if (to - at >= 4) out.push_back({at, to});
    };
    for (const auto& [a, b] : keep) {
        if (b <= at) continue;
        if (a >= end) break;
        run((std::min)(a, end));
        at = (std::max)(at, b);
    }
    run(end);
    return out;
}

// ---- poles ----

Lines plan_lines(const Network& n, const std::function<int(int)>& wanted, const std::function<bool(V2d)>& free) {
    Lines o;
    struct End {
        int pole;
        V2d out; // out of its street, into the crossing
    };
    std::vector<std::vector<End>> ends(n.clusters.size());
    for (std::size_t i = 0; i < n.edges.size(); ++i) {
        const Edge& e = n.edges[i];
        if (e.inner || e.old || e.pieces.empty() || e.length < 12) continue;
        const int side = wanted(static_cast<int>(i));
        if (!side || (side < 0 ? e.cls.side_l_dm : e.cls.side_r_dm) < 14) continue;
        const double from = 3.4, L = e.length - 2 * from;
        const int k = (std::max)(1, static_cast<int>(std::lround(L / 32)));
        int last = -1;
        double last_s = 0;
        for (int q = 0; q <= k; ++q) {
            const double s0 = from + L * q / k;
            for (const double by : {0.0, 1.5, -1.5, 3.0, -3.0}) {
                const double s = s0 + by;
                if (s < 1.5 || s > e.length - 1.5) continue;
                const OnStreet at = on_street(e, s);
                if (at.kind != 0) continue;
                PoleAt p;
                p.p = at.p + right_of(at.d) * (side * (e.cls.road_half() + 0.5)), p.d = at.d, p.z = at.z + 0.25, p.edge = static_cast<int>(i), p.side = side, p.s = s;
                p.seed = mix(e.osm.empty() ? e.way : e.osm.front(), q * 8 + side);
                if (!free(p.p)) continue;
                const int me = static_cast<int>(o.poles.size());
                o.poles.push_back(p);
                if (last >= 0 && s - last_s < 55) o.spans.push_back({last, me});
                if (q == 0 && e.a >= 0) ends[static_cast<std::size_t>(e.a)].push_back({me, at.d * -1.0});
                if (q == k && e.b >= 0) ends[static_cast<std::size_t>(e.b)].push_back({me, at.d});
                last = me, last_s = s;
                break;
            }
        }
    }
    // over a crossing: to the one straight ahead
    for (const auto& v : ends) {
        std::vector<char> used(v.size(), 0);
        for (;;) {
            double best = 46;
            std::size_t a = 0, b = 0;
            for (std::size_t i = 0; i < v.size(); ++i)
                for (std::size_t j = i + 1; j < v.size(); ++j) {
                    if (used[i] || used[j]) continue;
                    const V2d to = o.poles[static_cast<std::size_t>(v[j].pole)].p - o.poles[static_cast<std::size_t>(v[i].pole)].p;
                    const double l = len(to);
                    if (l < 4 || l >= best || dot(to, v[i].out) < l * 0.9 || dot(to, v[j].out) > l * -0.9) continue;
                    best = l, a = i, b = j;
                }
            if (best >= 46) break;
            used[a] = used[b] = 1, o.spans.push_back({v[a].pole, v[b].pole});
        }
    }
    return o;
}

} // namespace omsi::routegen::corners

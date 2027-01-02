// Part of city_look.cpp: the looks of the rest of the world. Nobody has photographed sheets of them, so each is lent the
// fronts of other looks that would not be out of place there (by their number in the lender's fronts.csv: plain blocks
// with air conditioners for China, white shutters for the Alps; never half-timbering in Chongqing nor painted Genoese
// palaces in Lagos), with their pictures of the night, and has the storeys, roofs and wall colours of its own.

struct World {
    const char *id, *name;
    float pitched, slope, chimneys, setback, railing, garage, balcony, plot; // (as make_looks has them)
    int lo, hi, flats_lo, flats_hi, low_m2; // storeys of a building, of a block of flats; under so many m2 it is a low house
    float ac;
    char tank;
    float eave, wood;
    const char* loans;
    Rgb walls[6];
};
constexpr World kWorld[] = {
    {"china", "China, Hong Kong y Taiwán", 0.06f, 15.f, 0.f, 0.f, 0.f, 0.f, 0.8f, 12.f, 4, 7, 11, 33, 130, 0.9f, 'c', 0.f, 0.f,
     "poland:29,31,32,34,44,45,50,67,33,48,52,53,60,72,37,46;ba_9dejulio:5,18,27,44,46,0,7,13,17,24,29,30,31,32,10,12,21,11,28,16,25,22,52,54,48;"
     "germany:2,7,8,9,4,6;ba_solano:13,28,52,32,54,36,1,5,7,37,63,48,17,60",
     {{222, 220, 212}, {214, 204, 182}, {196, 176, 160}, {186, 190, 186}, {190, 204, 186}, {204, 178, 130}}},
    {"japan", "Japón", 0.75f, 26.f, 0.f, 0.8f, 0.15f, 0.25f, 0.35f, 8.f, 2, 3, 4, 11, 110, 0.5f, 0, 0.5f, 0.f,
     "germany:41,44,39,50,1,5,25,73,72,66,62,67,30,8,9,7,35,31,6,88,86;netherlands:16,17,19,20,30,27,14,7,74,37;usa:19,48,9,52,6,57,60,54,69;"
     "ba_colegiales:16,49,20,36,32,59,61,12;ba_9dejulio:7,24,29,17,44",
     {{226, 224, 218}, {206, 198, 184}, {180, 178, 174}, {160, 140, 122}, {140, 132, 126}, {214, 208, 190}}},
    {"korea", "Corea", 0.2f, 20.f, 0.f, 0.3f, 0.1f, 0.15f, 0.3f, 10.f, 3, 5, 12, 25, 90, 0.7f, 'r', 0.f, 0.f,
     "netherlands:15,32,22,18,28,29,16,19,23,7,8,38,34,35,37,31;germany:4,7,2,8,9,6,88;poland:45,44,50,34,30,31,74;"
     "ba_9dejulio:13,7,18,27,17,44,46,0,30,32,15,10,49",
     {{160, 92, 74}, {170, 108, 86}, {214, 208, 198}, {190, 186, 178}, {150, 120, 104}, {224, 222, 216}}},
    {"seasia", "Sudeste asiático", 0.45f, 24.f, 0.f, 0.4f, 0.5f, 0.3f, 0.5f, 5.2f, 2, 4, 5, 20, 45, 0.8f, 'r', 0.55f, 0.f,
     "ba_9dejulio:4,13,30,31,7,17,26,0,5,27,44,46,23,12,21,29,11,28,16,25,54,52;ba_flores:8,14,36,38,17,13,3,24,19,34,23,20,39,42,56,54,50;"
     "spain:22,11,54,53,9,32,31,36,30,57,59,45",
     {{224, 214, 186}, {232, 222, 150}, {176, 206, 200}, {222, 180, 168}, {216, 216, 212}, {186, 196, 160}}},
    {"south_asia", "India y sur de Asia", 0.04f, 12.f, 0.f, 0.2f, 0.4f, 0.1f, 0.7f, 8.f, 2, 4, 4, 12, 60, 0.6f, 'c', 0.f, 0.f,
     "ba_9dejulio:4,13,30,31,7,17,18,27,5,0,44,46,24,23,10,11,28,25,16,54,53;ba_solano:54,19,36,52,24,13,28,1,2,5,45,46,40,50,17,14,66,63,60;"
     "ba_colegiales:40,44,6,26,50,43,27,2,62;italy:35,31,32,39,49;spain:22,11,53",
     {{224, 206, 160}, {226, 190, 120}, {206, 160, 140}, {180, 200, 206}, {222, 216, 204}, {200, 196, 186}}},
    {"gulf", "Países del Golfo", 0.02f, 14.f, 0.f, 2.2f, 0.f, 0.3f, 0.15f, 14.f, 1, 2, 5, 20, 150, 0.6f, 'r', 0.f, 0.f,
     "spain:54,53,56,31,34,52,19,33,60;italy:45,32,23,21,49;ba_colegiales:45,35,16,49,20,41,9,11,61,62;ba_9dejulio:44,46,29,24,22,28,7,54",
     {{226, 214, 192}, {216, 200, 172}, {232, 228, 220}, {204, 190, 168}, {222, 206, 178}, {228, 218, 200}}},
    {"africa", "África", 0.6f, 20.f, 0.f, 2.f, 0.4f, 0.1f, 0.1f, 11.f, 1, 2, 3, 5, 140, 0.25f, 'r', 0.45f, 0.f,
     "ba_solano:1,2,5,7,9,12,31,35,37,45,49,46,54,52,32,13,28,11,50,40,63,14,17,42,48;ba_colegiales:26,50,42,35,62,61;ba_flores:1,8,16,10,32,23,34,57;"
     "ba_9dejulio:5,18,27,4,29,24,23,21,46,44,31,52;poland:40,56,55,35,62,63,66,61;italy:32,21,23",
     {{222, 208, 174}, {214, 186, 138}, {200, 180, 160}, {226, 222, 212}, {186, 200, 196}, {206, 150, 120}}},
    {"maghreb", "Magreb, Egipto y Cercano Oriente", 0.03f, 14.f, 0.f, 0.f, 0.1f, 0.1f, 0.5f, 9.f, 2, 4, 4, 7, 60, 0.4f, 'r', 0.f, 0.f,
     "spain:0,38,33,53,54,15,21,6,56,47,20,37,29,27,34,35,48,39,36,19,49,52,24,28,45,60,58;italy:21,32,26,23,33,19,22,44,25,8,18,17,28,30,37;"
     "ba_9dejulio:46,5,18,29,24,31,17,44,28,11,25,53,54",
     {{232, 228, 220}, {224, 208, 180}, {212, 190, 158}, {226, 216, 200}, {204, 176, 148}, {230, 222, 204}}},
    {"alpine", "Los Alpes", 0.97f, 25.f, 0.8f, 3.f, 0.1f, 0.3f, 0.85f, 12.f, 2, 3, 3, 5, 60, 0.f, 0, 1.2f, 0.75f,
     "germany:34,37,38,50,36,32,33,49,11,62,63,66,35,22,46,1,4,6,64,65,30,85,86,87;poland:55,54,6,8,0,16,14,33,58,61;italy:23,14,40,1,52;spain:52",
     {{236, 234, 228}, {236, 234, 228}, {230, 222, 202}, {226, 212, 180}, {234, 230, 222}, {222, 214, 198}}},
    {"austria", "Austria y Suiza: ciudades y llano", 0.9f, 33.f, 0.7f, 3.f, 0.35f, 0.35f, 0.3f, 12.f, 2, 3, 4, 6, 60, 0.f, 0, 0.6f, 0.12f,
     "germany:22,46,47,48,12,18,21,82,35,7,8,64,65,13,1,49,11,51,17,34,38,39,41,44,50,33,36,32,84,25,62,63,66,71,73,79,80,85,86;"
     "poland:4,11,13,25,5,2,22,28,32,45,44,29,0,6,8,20,21,55,54,14,15,16,19,33,61",
     {{230, 216, 176}, {234, 230, 220}, {214, 206, 196}, {206, 214, 198}, {226, 204, 184}, {232, 226, 208}}},
    {"tropics", "Caribe, Guayanas y Pacífico", 0.8f, 24.f, 0.f, 2.6f, 0.4f, 0.2f, 0.2f, 11.f, 1, 2, 3, 5, 120, 0.4f, 'r', 0.5f, 0.f,
     "usa:14,63,0,56,55,9,15,16,13,8,39,59,60,54;spain:22,33,38,42,41,32,9,30,31,20;ba_solano:49,31,7,5,1,45,32,13,28,63,48,60;ireland:48,17,41,32,47,34",
     {{176, 208, 208}, {232, 212, 150}, {226, 180, 168}, {232, 230, 224}, {184, 206, 170}, {200, 190, 214}}},
    // plaster in the yellow of the empire, ochre, pale green; the panel estates of 4, 5 and 10 storeys; tiled roofs less steep
    // than the Polish ones
    {"hungary", "Hungría", 0.8f, 36.f, 0.55f, 2.5f, 0.6f, 0.3f, 0.35f, 14.f, 1, 2, 4, 10, 60, 0.15f, 0, 0.35f, 0.f,
     "poland:0,2,4,5,11,12,13,17,19,22,25,28,29,31,32,33,34,44,45,48,50,1,6,8,14,15,16,18,20,21,54,55,59,60,61,36,39,51,58,62,63,66;"
     "germany:12,18,21,22,46,47,48,82,2,4,6,7,8,9,1,49,11,34,38,39,41,44,50,62,63,66,73,79,80,85",
     {{232, 204, 134}, {224, 188, 120}, {236, 226, 200}, {202, 212, 184}, {214, 196, 178}, {226, 208, 168}}},
};
void add_world(std::vector<CityLook>& v) {
    for (const World& w : kWorld) {
        CityLook l;
        l.id = w.id, l.name = w.name, l.loans = w.loans;
        l.pitched = w.pitched, l.slope = w.slope, l.chimneys = w.chimneys, l.setback = w.setback, l.railing = w.railing, l.garage = w.garage, l.balcony = w.balcony;
        l.plot = w.plot, l.storeys_lo = w.lo, l.storeys_hi = w.hi, l.flats_lo = w.flats_lo, l.flats_hi = w.flats_hi, l.low_m2 = w.low_m2;
        l.ac = w.ac, l.tank = w.tank, l.eave = w.eave, l.wood = w.wood;
        l.walls.assign(std::begin(w.walls), std::end(w.walls));
        v.push_back(std::move(l));
    }
}

// ---- which country goes with which look, beyond the ones look_for has ----
struct Lands {
    const char *look, *of;
};
constexpr Lands kLands[] = {
    {"china", "CN HK MO TW"}, {"japan", "JP"}, {"korea", "KR KP"},
    {"seasia", "VN TH MY SG ID PH KH LA MM BN TL PG CX CC"},
    {"south_asia", "IN PK BD LK NP BT MV IO"},
    {"gulf", "AE SA QA KW BH OM"},
    {"maghreb", "MA EH DZ TN LY EG SD PS JO LB SY IQ IR AF YE"},
    {"africa", "NG GH CI SN ML BF NE TG BJ LR SL GN GW GM MR TD CF CM GA CG CD GQ ST AO ZM ZW MW MZ NA BW LS SZ TZ KE UG RW BI ET ER DJ SO SS MG KM SC MU RE YT SH"},
    {"tropics", "JM HT BS TT BB LC VC GD AG DM KN BZ GY SR GF AW CW SX BQ BM KY TC VG VI AI MS GP MQ BL MF FJ WS TO VU SB KI TV NR CK NU TK PF NC WF PW FM MH GU MP AS NF PN"},
    {"poland", "GE AM AZ KZ KG UZ TJ TM MN XK"}, // (their blocks of panels are the same ones)
    {"austria", "AT CH LI"}, {"hungary", "HU"},
    {"england", "IM JE GG FK"}, {"ireland", "IS FO"}, {"germany", "GL AX SJ"}, {"spain", "GI"}, {"portugal", "CV"}, {"france", "MC PM"}, {"italy", "VA"},
};
const char* world_look(const std::string& cc) {
    if (cc.size() != 2) return nullptr;
    for (const Lands& l : kLands)
        if (const char* at = std::strstr(l.of, cc.c_str()); at && (at - l.of) % 3 == 0) return l.look;
    return nullptr;
}
// What the maps have under a country of Europe or the States and lies on another continent: Réunion, Bonaire, Puerto Rico...
std::string land_there(const std::string& cc, double lat, double lon) {
    if ((cc == "FR" || cc == "NL") && lat < 30) return lon > 20 ? (lon > 100 ? "NC" : "RE") : "GP";
    if (cc == "US" && lat < 19.5 && lon > -70 && lon < 0) return "PR";
    if (cc == "US" && lat < 25 && (lon > 100 || lat < 0)) return "GU";
    if (cc == "CH" && lat < 46.45 && lon > 8.4 && lon < 9.3) return "IT"; // (Ticino)
    return cc;
}

// ---- without a network: a place in each of them, and in the far parts of the countries they lie beside ----
constexpr Anchor kWorldAnchors[] = {
    {"CN", 29.55f, 106.55f}, {"CN", 31.2f, 121.45f}, {"CN", 39.9f, 116.4f}, {"CN", 23.1f, 113.3f}, {"CN", 30.6f, 114.3f}, {"CN", 34.3f, 108.9f}, {"CN", 45.75f, 126.65f}, {"CN", 41.8f, 123.4f}, {"CN", 43.8f, 87.6f}, {"CN", 25.05f, 102.7f},
    {"CN", 29.65f, 91.1f}, {"CN", 26.1f, 119.3f}, {"CN", 40.8f, 111.7f}, {"CN", 36.1f, 103.8f}, {"CN", 20.0f, 110.35f}, {"CN", 22.8f, 108.35f}, {"CN", 36.65f, 117.0f}, {"CN", 39.45f, 76.0f}, {"HK", 22.32f, 114.17f}, {"MO", 22.19f, 113.54f},
    {"TW", 25.05f, 121.55f}, {"TW", 22.65f, 120.3f}, {"JP", 35.7f, 139.7f}, {"JP", 34.7f, 135.5f}, {"JP", 33.6f, 130.4f}, {"JP", 43.05f, 141.35f}, {"JP", 26.2f, 127.7f}, {"JP", 38.25f, 140.85f}, {"KR", 37.55f, 127.0f}, {"KR", 35.2f, 129.05f},
    {"KP", 39.05f, 125.75f}, {"MN", 47.9f, 106.9f}, {"VN", 21.05f, 105.85f}, {"VN", 10.8f, 106.7f}, {"VN", 16.05f, 108.2f}, {"TH", 13.75f, 100.5f}, {"TH", 18.8f, 99.0f}, {"TH", 16.45f, 102.8f}, {"TH", 7.0f, 100.45f}, {"MY", 3.15f, 101.7f},
    {"MY", 1.55f, 110.35f}, {"MY", 5.95f, 116.05f}, {"SG", 1.3f, 103.85f}, {"ID", -6.2f, 106.8f}, {"ID", -7.25f, 112.75f}, {"ID", 3.6f, 98.65f}, {"ID", -5.15f, 119.4f}, {"ID", -8.65f, 115.2f}, {"ID", -1.25f, 116.85f}, {"ID", -2.55f, 140.7f},
    {"ID", -3.0f, 104.75f}, {"PH", 14.6f, 121.0f}, {"PH", 10.3f, 123.9f}, {"PH", 7.1f, 125.6f}, {"KH", 11.55f, 104.9f}, {"LA", 17.95f, 102.6f}, {"MM", 16.8f, 96.15f}, {"MM", 21.95f, 96.1f}, {"PG", -9.45f, 147.2f}, {"TL", -8.55f, 125.55f},
    {"IN", 28.6f, 77.2f}, {"IN", 19.05f, 72.9f}, {"IN", 22.55f, 88.35f}, {"IN", 13.05f, 80.25f}, {"IN", 12.95f, 77.6f}, {"IN", 17.4f, 78.45f}, {"IN", 23.0f, 72.6f}, {"IN", 26.15f, 91.75f}, {"IN", 9.95f, 76.3f}, {"IN", 21.15f, 79.1f},
    {"PK", 24.85f, 67.0f}, {"PK", 31.55f, 74.35f}, {"PK", 33.7f, 73.05f}, {"PK", 30.2f, 67.0f}, {"BD", 23.8f, 90.4f}, {"LK", 6.95f, 79.85f}, {"NP", 27.7f, 85.3f}, {"BT", 27.45f, 89.65f}, {"MV", 4.2f, 73.5f}, {"AF", 34.55f, 69.2f},
    {"AF", 34.35f, 62.2f}, {"IR", 35.7f, 51.4f}, {"IR", 29.6f, 52.55f}, {"IR", 36.3f, 59.6f}, {"IR", 38.05f, 46.3f}, {"IR", 31.3f, 48.7f}, {"IR", 27.2f, 56.3f}, {"IQ", 33.3f, 44.4f}, {"IQ", 30.5f, 47.8f}, {"IQ", 36.2f, 44.0f},
    {"SA", 24.7f, 46.7f}, {"SA", 21.5f, 39.2f}, {"SA", 26.4f, 50.05f}, {"SA", 18.2f, 42.5f}, {"SA", 28.4f, 36.6f}, {"AE", 25.2f, 55.3f}, {"AE", 24.45f, 54.4f}, {"QA", 25.3f, 51.5f}, {"KW", 29.35f, 48.0f}, {"BH", 26.2f, 50.55f},
    {"OM", 23.6f, 58.4f}, {"OM", 17.0f, 54.1f}, {"YE", 15.35f, 44.2f}, {"YE", 12.8f, 45.0f}, {"JO", 31.95f, 35.9f}, {"LB", 33.9f, 35.5f}, {"SY", 33.5f, 36.3f}, {"SY", 36.2f, 37.15f}, {"PS", 31.5f, 34.45f}, {"EG", 31.2f, 29.9f},
    {"EG", 25.7f, 32.65f}, {"LY", 32.9f, 13.2f}, {"LY", 32.1f, 20.05f}, {"TN", 36.8f, 10.2f}, {"TN", 34.75f, 10.75f}, {"DZ", 36.75f, 3.05f}, {"DZ", 35.7f, -0.65f}, {"DZ", 36.35f, 6.6f}, {"MA", 31.65f, -8.0f}, {"MA", 35.75f, -5.8f},
    {"MA", 34.05f, -5.0f}, {"SD", 15.6f, 32.5f}, {"NG", 6.5f, 3.4f}, {"NG", 9.05f, 7.5f}, {"NG", 12.0f, 8.5f}, {"NG", 4.8f, 7.0f}, {"GH", 5.6f, -0.2f}, {"GH", 6.7f, -1.6f}, {"CI", 5.35f, -4.0f}, {"SN", 14.7f, -17.45f},
    {"ML", 12.65f, -8.0f}, {"BF", 12.35f, -1.5f}, {"NE", 13.5f, 2.1f}, {"GN", 9.6f, -13.6f}, {"SL", 8.5f, -13.2f}, {"LR", 6.3f, -10.8f}, {"BJ", 6.4f, 2.4f}, {"MR", 18.1f, -15.95f}, {"TD", 12.1f, 15.05f}, {"CM", 4.05f, 9.7f},
    {"CM", 3.85f, 11.5f}, {"CF", 4.4f, 18.55f}, {"GA", 0.4f, 9.45f}, {"CD", -4.3f, 15.3f}, {"CD", -11.65f, 27.5f}, {"CD", 0.5f, 25.2f}, {"AO", -8.85f, 13.25f}, {"AO", -14.9f, 13.5f}, {"KE", -1.3f, 36.8f}, {"KE", -4.05f, 39.65f},
    {"ET", 9.0f, 38.75f}, {"SO", 2.05f, 45.3f}, {"DJ", 11.6f, 43.15f}, {"SS", 4.85f, 31.6f}, {"UG", 0.35f, 32.6f}, {"RW", -1.95f, 30.05f}, {"TZ", -6.8f, 39.2f}, {"TZ", -3.4f, 36.7f}, {"ZM", -15.4f, 28.3f}, {"ZW", -17.85f, 31.05f},
    {"ZW", -20.15f, 28.6f}, {"MW", -13.95f, 33.8f}, {"MZ", -25.95f, 32.6f}, {"MZ", -19.85f, 34.85f}, {"MG", -18.9f, 47.5f}, {"BW", -24.65f, 25.9f}, {"NA", -22.55f, 17.1f}, {"MU", -20.15f, 57.5f}, {"RE", -20.9f, 55.45f}, {"SZ", -26.3f, 31.15f},
    {"ZA", -29.85f, 31.0f}, {"ZA", -33.95f, 25.6f}, {"ZA", -29.1f, 26.2f}, {"KZ", 43.25f, 76.9f}, {"KZ", 51.15f, 71.45f}, {"KZ", 47.1f, 51.9f}, {"UZ", 41.3f, 69.25f}, {"UZ", 39.65f, 66.95f}, {"KG", 42.85f, 74.6f}, {"TJ", 38.55f, 68.8f},
    {"TM", 37.95f, 58.4f}, {"GE", 41.7f, 44.8f}, {"AM", 40.2f, 44.5f}, {"AZ", 40.4f, 49.85f}, {"RU", 43.1f, 131.9f}, {"RU", 48.5f, 135.05f}, {"RU", 52.3f, 104.3f}, {"RU", 52.05f, 113.5f}, {"RU", 50.3f, 127.55f}, {"RU", 55.05f, 82.9f},
    {"RU", 56.85f, 60.6f}, {"RU", 62.05f, 129.7f}, {"RU", 55.0f, 73.4f}, {"RU", 43.6f, 39.75f}, {"RU", 48.7f, 44.5f}, {"RU", 55.8f, 49.1f}, {"RU", 69.0f, 33.1f}, {"RU", 43.0f, 47.5f}, {"RU", 46.95f, 142.75f}, {"RU", 53.0f, 158.65f},
    {"HU", 48.1f, 20.78f}, {"HU", 46.25f, 20.15f}, {"HU", 46.07f, 18.23f}, {"HU", 47.68f, 17.63f}, {"HU", 47.95f, 21.72f}, {"HU", 46.9f, 19.69f}, {"TR", 37.0f, 35.3f}, {"TR", 37.9f, 40.25f}, {"TR", 41.0f, 39.7f}, {"TR", 38.4f, 27.15f}, {"CY", 35.15f, 33.35f}, {"IL", 32.8f, 35.0f}, {"IL", 31.25f, 34.8f}, {"IS", 64.15f, -21.95f}, {"FO", 62.0f, -6.8f}, {"CV", 14.9f, -23.5f},
    {"HN", 14.1f, -87.2f}, {"SV", 13.7f, -89.2f}, {"NI", 12.1f, -86.25f}, {"BZ", 17.5f, -88.2f}, {"PR", 18.4f, -66.1f}, {"JM", 18.0f, -76.8f}, {"HT", 18.55f, -72.35f}, {"BS", 25.05f, -77.35f}, {"TT", 10.65f, -61.5f}, {"BB", 13.1f, -59.6f},
    {"GP", 16.25f, -61.55f}, {"MQ", 14.6f, -61.05f}, {"CW", 12.1f, -68.9f}, {"GY", 6.8f, -58.15f}, {"SR", 5.85f, -55.2f}, {"GF", 4.95f, -52.3f}, {"FJ", -18.15f, 178.45f}, {"NC", -22.25f, 166.45f}, {"PF", -17.55f, -149.55f}, {"SB", -9.45f, 159.95f},
    {"VU", -17.75f, 168.3f}, {"WS", -13.85f, -171.75f}, {"GU", 13.45f, 144.75f}, {"AU", -12.45f, 130.85f}, {"AU", -19.25f, 146.8f}, {"AU", -16.9f, 145.75f}, {"AU", -34.95f, 138.6f}, {"AU", -23.7f, 133.9f}, {"US", 21.3f, -157.85f}, {"US", 61.2f, -149.9f},
    {"CH", 47.55f, 7.6f}, {"AT", 46.62f, 14.3f}, {"NO", 69.65f, 18.95f}, {"NO", 69.7f, 30.0f}, {"FI", 68.65f, 27.55f}, {"GI", 36.14f, -5.35f}, {"ES", 36.15f, -5.47f}, {"ES", 35.89f, -5.31f}, {"ES", 35.29f, -2.94f},
    {"GR", 36.44f, 28.22f}, {"TR", 36.9f, 30.7f}, {"TR", 38.5f, 43.4f}, {"TR", 37.05f, 37.4f}, {"TR", 36.2f, 36.15f}, {"BR", 2.8f, -60.7f}, {"ZA", -25.45f, 30.95f}, {"ZA", -22.35f, 30.05f}, {"RU", 43.0f, 44.7f}, {"RU", 51.75f, 55.1f},
    {"HR", 42.65f, 18.1f}, {"SE", 67.85f, 20.2f}, {"SE", 65.6f, 22.15f}, {"DE", 47.7f, 9.2f}, {"DE", 48.6f, 13.45f}, {"DE", 47.85f, 12.95f}, {"DE", 47.5f, 11.1f}, {"DE", 47.75f, 10.3f}, {"IT", 45.8f, 9.05f}, {"IT", 46.5f, 11.35f}, {"IT", 46.05f, 11.1f},
    {"FR", 45.9f, 6.15f}, {"FR", 45.2f, 5.7f}, {"FR", 45.9f, 6.85f}, {"HU", 47.7f, 16.6f}, {"SI", 46.55f, 15.65f}, {"CH", 46.02f, 7.75f}, {"CH", 46.25f, 7.35f}, {"CH", 46.5f, 9.85f}, {"AT", 47.15f, 10.6f}, {"AT", 47.35f, 13.2f},
    {"XK", 42.65f, 21.15f}, {"ME", 42.45f, 19.25f}, {"MK", 42.0f, 21.45f}, {"AL", 41.35f, 19.8f}, {"MD", 47.0f, 28.85f}, {"UA", 46.5f, 30.75f}, {"UA", 48.45f, 35.05f}, {"UA", 50.0f, 36.25f}, {"FK", -51.7f, -57.85f}, {"MT", 35.9f, 14.5f},
};

// ---- the Alps: a village up in them is built otherwise than the towns at their foot ----
constexpr double kAlps[][2] = {{44.0, 5.9}, {44.9, 5.6}, {45.9, 6.0}, {46.5, 6.9}, {46.8, 7.5}, {47.1, 8.55}, {47.45, 9.4}, {47.6, 10.0}, {47.7, 11.2}, {47.87, 12.2}, {47.87, 13.1}, {47.95, 14.2}, {47.95, 15.4}, {47.65, 15.95},
                               {47.0, 15.15}, {46.4, 14.8}, {46.1, 13.4}, {46.0, 12.4}, {45.8, 11.4}, {45.75, 10.6}, {45.9, 9.6}, {46.0, 8.6}, {45.6, 7.8}, {45.0, 7.1}, {44.4, 7.2}, {43.95, 7.4}};
bool in_alps(double la, double lo) {
    bool in = false;
    const std::size_t n = std::size(kAlps);
    for (std::size_t i = 0, j = n - 1; i < n; j = i++)
        if ((kAlps[i][0] > la) != (kAlps[j][0] > la) && lo < (kAlps[j][1] - kAlps[i][1]) * (la - kAlps[i][0]) / (kAlps[j][0] - kAlps[i][0]) + kAlps[i][1]) in = !in;
    return in;
}
// up: how high the ground is there, m (NaN: not known)
bool alpine(const std::string& cc, double la, double lo, double up) {
    if (!in_alps(la, lo)) return false;
    const bool home = cc == "AT" || cc == "CH" || cc == "LI";
    return std::isnan(up) ? home : up >= (home ? 400.0 : 520.0) && (home || cc == "DE" || cc == "IT" || cc == "FR" || cc == "SI");
}

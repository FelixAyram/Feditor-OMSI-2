#include "omsi/map_assistant.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string_view>

namespace omsi::assistant {
namespace {

// The words, already folded; "x*": whatever begins with x.
constexpr const char* kPut =
    "pon pone poner poneme ponme ponele ponga* pongas pongamos agreg* anad* coloc* coloque* mete meteme planta plantar plante suma sumar sumale "
    "put place add adding insert set plant poe ponha* adicion* bota botar bote insira inserir acrescent* setz* stell* fug* pflanz* platzier* hinzu*";
constexpr const char* kFill = "llen* rellen* complet* fill filling encha encher enche preench* full fulle fullen auffull* bebau*";
constexpr const char* kRemove =
    "borr* elimin* quita quitar quitame quite quites saca sacar sacame saque saques remove removing delete deleting erase clear apag* exclu* remov* tira "
    "tirar tire retir* losch* entfern* beseitig* weg";
constexpr const char* kClean = "limpi* limpa limpar limpe clean cleanup depur* aufraum* bereinig* sauber*";
constexpr const char* kGo =
    "llev* ir anda andate vamos vayamos ve vete mostr* muestr* busc* encontr* go take jump show find teleport* leve levar leva vai va ache achar procur* geh "
    "gehe gehen fahr* spring* zeig* finde finden such* bring*";
constexpr const char* kMake =
    "gener* crea crear cree creame create creating cria criar crie hace hacer hacela hacelo haceme haz haga arma armar armame make build "
    "faz faca fazer gera gere gerar erzeug* erstell* mach* bau baue bauen";
// only the way a street runs can be changed; the rest it does not do
constexpr const char* kChange = "turn convert* convier* cambi* change muda mude mudar transform* verwandl* ander* wandel* umwandel*";
constexpr const char* kOther =
    "mov* gira girar gire rotar rotate copi* copy duplicar reemplaz* replace substitu* ersetz* agrand* achic* ensanch* pint* paint* renom* rename* subi subir "
    "sube bajar baja baje raise lower scale resize versch* dreh* kopier* streich* umbenenn* ver ocult* hide abri abrir abre open guard* save speicher*";
constexpr const char* kUndo = "deshac* deshaz undo desfa* desfe* revert* ruckgangig zurucknehm*";
constexpr const char* kHelp = "ayuda ayudame help ajuda ajude hilfe";

constexpr const char* kTree = "arbol* arbolito* tree trees arvor* baum* baeum*";
constexpr const char* kLamp =
    "farol* luminaria* lampara* lampada* luz luces poste postes light lights lamp lamps lamppost* streetlight* streetlamp* laterne* strassenlaterne* lampe* "
    "strassenlampe* beleuchtung alumbrado iluminacion iluminacao";
constexpr const char* kHouse =
    "casa casas casita* edifici* vivienda* house houses building* home homes predio* moradia* haus hauser* haeuser* wohnhaus* wohnhauser* gebaude* gebaeude*";
constexpr const char* kBench = "banco bancos asiento* bench benches seat seats bank banke baenke sitzbank* parkbank*";
constexpr const char* kBin =
    "tacho tachos basurero* cesto* papelera* bin bins trash trashcan* litter garbage lixeira* mulleimer* papierkorb* abfalleimer* mulltonne* mulltonn*";
constexpr const char* kStop = "parada* paradero* stop stops busstop* ponto pontos paragem paragens haltestelle* bushaltestelle*";
constexpr const char* kShelter = "refugio* garita* techo techito marquesina* shelter* abrigo* cobertura coberto coberta wartehaus* unterstand* uberdach*";
constexpr const char* kBump = "lomo lomos lomada* bump bumps hump humps speedbump* lombada* molas bodenschwelle* bremsschwelle* schwelle*";
constexpr const char* kStreet = "calle calles callecita* callejon* avenida* street* road* avenue* rua ruas estrada* ruta* camino* strasse* allee";
constexpr const char* kBlock =
    "manzana* cuadra* bloque* block blocks quarteir* quadra* hausblock* hauserblock* baublock* terreno* baldio* lote lotes lot lots field grundstuck* feld";
constexpr const char* kSelected = "seleccion* elegid* marcad* selected selection selecion* escolhid* ausgewahl* gewahlt* markiert* chosen";
constexpr const char* kObject = "objeto* object* objekt*";
constexpr const char* kThis = "este esta esto this dies* essa esse catalogo catalog catalogue katalog*";
constexpr const char* kTwice = "repetid* duplicad* duplicate* encimad* superpuest* sobrepost* doubled repeated doppelt* duplikat* dobles";
constexpr const char* kHere = "aca aqui ahi alli here hier hierher dort there";
constexpr const char* kLeft = "izquierd* left esquerd* links linke*";
constexpr const char* kRight = "derech* right direit* rechts rechte*";
constexpr const char* kBoth = "ambos ambas both beide beiden beider beidseit*";
constexpr const char* kSides = "costados lados sides seiten veredas aceras calcadas sidewalks gehwege*";
constexpr const char* kASide = "lado lados costado costados side sides seite seiten vereda veredas acera aceras calcada calcadas sidewalk sidewalks";
constexpr const char* kTwo = "dos two dois duas zwei cada each jede* jeden";
constexpr const char* kTurns = "altern* intercal* zigzag tresbol* abwechsel* versetzt*";
constexpr const char* kEvery = "cada every alle jede* each";
constexpr const char* kMetres = "m mt mts metro metros metre metres meter meters metern";
constexpr const char* kAround = "alrededor radio cerca radius within around raio redor umkreis umgebung";
constexpr const char* kLine = "linea* line lines linha* linie* buslinie* colectivo* ramal* omnibus onibus ruta route recorrido* rota bus";
constexpr const char* kNumber = "n nr no num numero number nummer";
constexpr const char* kNamed = "llamad* nombre nombrad* called named name chamad* nome namens genannt";
constexpr const char* kNot = "not don dont don't never nao nunca nicht kein keine keinen without ohne sin sem except excepto salvo ausser";
constexpr const char* kOneWay = "einbahn* oneway";
constexpr const char* kBothWays = "gegenverkehr* zweirichtung* twoway";
// what stands between "take me" and the place
constexpr const char* kSmall =
    "a al la el los las lo me nos hasta hacia para ao aos o os as um uma un una to the towards into zu zum zur nach den die das dem der uns mich mir ate donde "
    "esta wo ist where is em in on no na do da de del por favor please bitte y e und and hinzu";
constexpr const char* kConnect = "de del en in von from do da na no por for fur mit con com with and y e und aus bei";

bool is(std::string_view w, const char* list) {
    for (std::string_view l = list; !l.empty();) {
        const auto sp = l.find(' ');
        const auto p = l.substr(0, sp);
        l = sp == l.npos ? std::string_view{} : l.substr(sp + 1);
        if (p.empty()) continue;
        if (p.back() == '*' ? w.substr(0, p.size() - 1) == p.substr(0, p.size() - 1) : w == p) return true;
    }
    return false;
}

char32_t next(const std::string& s, std::size_t& i) { // (a broken byte comes out as itself)
    const auto c = static_cast<unsigned char>(s[i++]);
    const int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (i + static_cast<std::size_t>(more) > s.size()) return c;
    char32_t u = more == 3 ? c & 0x07u : more == 2 ? c & 0x0Fu : more == 1 ? c & 0x1Fu : c;
    for (int k = 0; k < more; ++k) {
        const auto d = static_cast<unsigned char>(s[i]);
        if ((d & 0xC0) != 0x80) return c;
        u = (u << 6) | (d & 0x3Fu);
        ++i;
    }
    return u;
}
void append(std::string& o, char32_t u) {
    if (u < 0x80) return o += static_cast<char>(u), void();
    if (u < 0x800) o += static_cast<char>(0xC0 | (u >> 6));
    else {
        if (u < 0x10000) o += static_cast<char>(0xE0 | (u >> 12));
        else o += static_cast<char>(0xF0 | (u >> 18)), o += static_cast<char>(0x80 | ((u >> 12) & 0x3F));
        o += static_cast<char>(0x80 | ((u >> 6) & 0x3F));
    }
    o += static_cast<char>(0x80 | (u & 0x3F));
}
void fold_one(std::string& o, char32_t u) {
    // U+00C0..U+00FF and U+0100..U+017F by their plain letter ("?": several, or none)
    static constexpr char kLatin1[] = "aaaaaa?ceeeeiiii?nooooo?ouuuuy??aaaaaa?ceeeeiiii?nooooo?ouuuuy?y";
    static constexpr char kExtA[] = "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiii??jjkkkllllllllllnnnnnnnnnoooooo??rrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
    if (u < 0x80) return o += static_cast<char>(u >= 'A' && u <= 'Z' ? u + 32 : u), void();
    if (u == 0xDF || u == 0x1E9E) return o += "ss", void();
    if (u == 0xC6 || u == 0xE6) return o += "ae", void();
    if (u == 0x152 || u == 0x153) return o += "oe", void();
    if (u >= 0xC0 && u <= 0xFF && kLatin1[u - 0xC0] != '?') return o += kLatin1[u - 0xC0], void();
    if (u >= 0x100 && u <= 0x17F && kExtA[u - 0x100] != '?') return o += kExtA[u - 0x100], void();
    if (u >= 0x300 && u <= 0x36F) return; // (an accent written by itself)
    if (u >= 0x410 && u <= 0x42F) u += 0x20;
    else if (u >= 0x400 && u <= 0x40F) u += 0x50;
    else if (u >= 0x391 && u <= 0x3A9) u += 0x20;
    append(o, u);
}

struct Word {
    std::string w;             // folded
    std::size_t b = 0, e = 0;  // where it is in what was typed
    std::optional<float> n;    // a number
    bool first = false;        // the first after a full stop or a comma
};
bool quote(char32_t u) { return u == '"' || u == 0xAB || u == 0xBB || (u >= 0x201C && u <= 0x201F); }
bool letter(char32_t u) {
    if (u < 0x80) return (u >= '0' && u <= '9') || (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z');
    return !(u < 0xC0 || (u >= 0x2000 && u <= 0x206F) || u == 0xD7 || u == 0xF7 || (u >= 0x3000 && u <= 0x303F));
}

float number_word(const std::string& w) { // 0: none
    static constexpr const char* kUpTo[] = {"uno un una one ein eine einen um uma a an", "dos two dois duas zwei", "tres three drei", "cuatro four quatro vier",
                                            "cinco five funf",      "seis six sechs",       "siete seven sete sieben",   "ocho eight oito acht",
                                            "nueve nine nove neun", "diez ten dez zehn"};
    for (int i = 0; i < 10; ++i)
        if (is(w, kUpTo[i])) return static_cast<float>(i + 1);
    return is(w, "veinte twenty vinte zwanzig") ? 20.f : is(w, "docena dozen duzia dutzend") ? 12.f : 0.f;
}

std::vector<Word> words(const std::string& s, std::string& quoted) {
    std::vector<Word> v;
    bool first = true;
    std::size_t open = std::string::npos;
    for (std::size_t i = 0; i < s.size();) {
        const std::size_t at = i;
        const char32_t u = next(s, i);
        if (quote(u)) {
            if (open == std::string::npos) open = i;
            else {
                if (quoted.empty()) quoted = s.substr(open, at - open);
                open = std::string::npos;
            }
            continue;
        }
        if (open != std::string::npos) continue; // (a name: none of its words is an order)
        if (!letter(u)) {
            if (u == '.' || u == ',' || u == ';' || u == ':' || u == '\n') first = true;
            continue;
        }
        Word w;
        w.b = at, w.first = first, first = false;
        const bool digits = u >= '0' && u <= '9';
        fold_one(w.w, u);
        w.e = i;
        while (i < s.size()) {
            std::size_t j = i;
            const char32_t c = next(s, j);
            const bool point = digits && (c == '.' || c == ',') && j < s.size() && s[j] >= '0' && s[j] <= '9';
            if (!letter(c) && !point && c != '\'' && c != 0x2019) break;
            if (point) w.w += '.';
            else if (c == '\'' || c == 0x2019) w.w += '\'';
            else fold_one(w.w, c);
            w.e = i = j;
        }
        while (!w.w.empty() && w.w.back() == '\'') w.w.pop_back();
        if (digits) { // "12", "7.5", "12m"
            char* end = nullptr;
            const float n = std::strtof(w.w.c_str(), &end);
            const std::string rest = end;
            if (rest.empty() || is(rest, kMetres)) w.n = n;
            if (!rest.empty() && w.n) { // (as two words: the number, its unit)
                Word unit;
                unit.w = rest, unit.b = w.b, unit.e = w.e;
                w.w.resize(w.w.size() - rest.size());
                v.push_back(w);
                v.push_back(unit);
                continue;
            }
        }
        v.push_back(w);
    }
    if (open != std::string::npos && quoted.empty() && open < s.size()) quoted = s.substr(open); // (never closed)
    return v;
}

enum class Verb { none, put, fill, remove, clean, go, make, change, other, undo, help };
Verb verb_of(const std::string& w) {
    if (is(w, kUndo)) return Verb::undo;
    if (is(w, kClean)) return Verb::clean;
    if (is(w, kRemove)) return Verb::remove;
    if (is(w, kFill)) return Verb::fill;
    if (is(w, kPut)) return Verb::put;
    if (is(w, kMake)) return Verb::make;
    if (is(w, kGo)) return Verb::go;
    if (is(w, kHelp)) return Verb::help;
    if (is(w, kChange)) return Verb::change;
    if (is(w, kOther)) return Verb::other;
    return Verb::none;
}
Thing thing_of(const std::string& w) {
    if (is(w, kTree)) return Thing::tree;
    if (is(w, kLamp)) return Thing::lamp;
    if (is(w, kHouse)) return Thing::house;
    if (is(w, kBench)) return Thing::bench;
    if (is(w, kBin)) return Thing::bin;
    return Thing::none;
}

using Words = std::vector<Word>;
struct Clause {
    const std::string& typed;
    const std::string& quoted;
    Words v;
    Verb verb = Verb::none;

    std::size_t own = 0; // its first words: a name follows them

    [[nodiscard]] int at(const char* list) const {
        for (std::size_t i = 0; i < own; ++i)
            if (is(v[i].w, list)) return static_cast<int>(i);
        return -1;
    }
    [[nodiscard]] bool has(const char* list) const { return at(list) >= 0; }
    [[nodiscard]] bool pair(const char* a, const char* b) const { // one right after the other
        for (std::size_t i = 0; i + 1 < own; ++i)
            if (is(v[i].w, a) && is(v[i + 1].w, b)) return true;
        return false;
    }
    [[nodiscard]] std::string from(std::size_t i, std::size_t end) const { // as it was typed
        while (i < end && is(v[i].w, kSmall)) ++i;
        while (end > i && is(v[end - 1].w, kSmall)) --end;
        return i < end ? typed.substr(v[i].b, v[end - 1].e - v[i].b) : std::string{};
    }
};

Side side_of(const Clause& c) {
    if (c.has(kTurns)) return Side::turns;
    if (c.has(kBoth) || c.has(kSides)) return Side::both;
    for (std::size_t i = 0; i < c.v.size(); ++i)
        if (is(c.v[i].w, kTwo))
            for (std::size_t k = i + 1; k < c.v.size() && k <= i + 2; ++k)
                if (is(c.v[k].w, kASide)) return Side::both;
    const bool l = c.has(kLeft), r = c.has(kRight);
    return l && r ? Side::both : l ? Side::left : r ? Side::right : Side::unsaid;
}

void measures(const Clause& c, Order& o) {
    const auto& v = c.v;
    for (std::size_t i = 0; i < v.size(); ++i) {
        const float word = v[i].n ? 0.f : number_word(v[i].w), n = v[i].n ? *v[i].n : word;
        if (n <= 0.f) continue;
        const bool metres = i + 1 < v.size() && is(v[i + 1].w, kMetres), every = i > 0 && is(v[i - 1].w, kEvery);
        if (every && (metres || v[i].n)) {
            o.every = n;
        } else if (metres) {
            const bool round = c.has(kAround) || o.act == Act::remove || o.act == Act::fill;
            (round ? o.around : o.every) = n;
        } else {
            for (std::size_t k = i + 1; k < v.size() && k <= i + 2; ++k)
                if (thing_of(v[k].w) != Thing::none || is(v[k].w, kObject)) o.many = static_cast<int>(n);
        }
    }
}

std::string line_of(const Clause& c) { // "102", "24 Coastliner"; "": none said
    const int l = c.at(kLine);
    if (l < 0) return {};
    for (std::size_t i = static_cast<std::size_t>(l) + 1; i < c.v.size() && i <= static_cast<std::size_t>(l) + 4; ++i) {
        const auto& w = c.v[i].w;
        if (!std::any_of(w.begin(), w.end(), [](char ch) { return ch >= '0' && ch <= '9'; })) {
            if (is(w, kNumber) || is(w, kLine) || is(w, kSmall)) continue;
            return {};
        }
        std::size_t e = i + 1;
        while (e < c.v.size() && e < i + 4 && !c.v[e].first && !is(c.v[e].w, kConnect)) ++e;
        return c.from(i, e);
    }
    return {};
}

std::string name_of(const Clause& c) { // of a stop
    if (!c.quoted.empty()) return c.quoted;
    const int n = c.at(kNamed);
    return n < 0 ? std::string{} : c.from(static_cast<std::size_t>(n) + 1, c.v.size());
}

Why read_clause(const Clause& c, std::vector<Order>& out) {
    if (c.verb == Verb::other) return Why::unknown;
    Order o;
    const auto give = [&](Act a) {
        o.act = a;
        if (limit(o)) out.push_back(o);
        return Why::none;
    };
    if (c.verb == Verb::undo) return give(Act::undo);
    if (c.verb == Verb::help) return give(Act::help);
    if (c.verb == Verb::go) {
        std::size_t i = 0;
        while (i < c.v.size() && verb_of(c.v[i].w) != Verb::go) ++i;
        while (i < c.v.size() && verb_of(c.v[i].w) == Verb::go) ++i;
        o.text = c.quoted.empty() ? c.from(i, c.v.size()) : c.quoted;
        return o.text.empty() ? Why::place : give(Act::go);
    }
    std::vector<Thing> things;
    for (std::size_t i = 0; i < c.own; ++i) {
        const Thing t = thing_of(c.v[i].w);
        if (t == Thing::none || (t == Thing::lamp && i > 0 && is(c.v[i - 1].w, "traffic"))) continue;
        if (std::find(things.begin(), things.end(), t) == things.end()) things.push_back(t);
    }
    const bool object = c.has(kObject), selected = c.has(kSelected), street = c.has(kStreet), block = c.has(kBlock), here = c.has(kHere);
    const bool taking = c.verb == Verb::remove || c.verb == Verb::clean;
    if (things.empty() && object && !taking && (selected || c.has(kThis))) things.push_back(Thing::chosen);
    o.side = side_of(c);
    o.where = block ? Where::block : street || o.side != Side::unsaid ? Where::street : here ? Where::here : Where::unsaid;

    if (taking) {
        if (c.has(kTwice) || (c.verb == Verb::clean && things.empty() && !selected)) return give(Act::clean);
        if (c.has(kStop)) return Why::stops;
        if (selected && !street && !block) o.where = Where::selected;
        if (things.empty() && o.where != Where::selected) return Why::thing;
        o.act = Act::remove;
        measures(c, o);
        if (things.empty()) return give(Act::remove);
        for (const Thing t : things) o.thing = t, give(Act::remove);
        return Why::none;
    }
    if (things.empty() && c.has(kTwice) && object && c.verb != Verb::change) return give(Act::clean);
    if (c.has(kStop)) {
        o.shelter = c.has(kShelter);
        o.text = name_of(c);
        return give(Act::stop);
    }
    const bool one_way = c.has(kOneWay) || c.pair("mano mao sentido", "unica unico") || c.pair("unica unico solo", "mano mao sentido") || c.pair("one single", "way direction");
    const bool two_ways = c.has(kBothWays) || c.pair("doble dos dupla duplo two both ambos ambas beide", "mano manos sentido sentidos mao maos way ways direction directions richtungen") ||
                          c.pair("mano mao sentido", "doble dupla duplo");
    if (one_way || two_ways) return give(two_ways ? Act::both_ways : Act::one_way);
    if (c.verb == Verb::change) return Why::unknown;
    if (c.has(kBump)) return give(Act::bump);
    if (c.has(kLine) && things.empty() && (c.verb == Verb::make || c.verb == Verb::none)) {
        o.text = line_of(c);
        if (!o.text.empty()) return give(Act::line);
        if (c.verb == Verb::make) return Why::number;
    }
    if (things.empty()) return c.verb == Verb::none ? Why::unknown : Why::thing;
    if (c.verb == Verb::none && o.where == Where::unsaid) return Why::unknown; // ("trees": what about them?)
    Order m = o;
    m.act = c.verb == Verb::fill || o.where == Where::block ? Act::fill : Act::row;
    measures(c, m);
    for (const Thing t : things) {
        o = m, o.thing = t;
        Act a = Act::row;
        if (o.where == Where::block || (c.verb == Verb::fill && o.where != Where::street)) a = Act::fill;
        else if (o.where == Where::here) a = o.many > 1 ? Act::fill : Act::one;
        else if (o.where == Where::unsaid) a = t == Thing::house && o.many != 1 ? Act::fill : o.many == 1 ? Act::one : Act::row;
        give(a);
    }
    return Why::none;
}

} // namespace

std::string fold(const std::string& s) {
    std::string o;
    for (std::size_t i = 0; i < s.size();) fold_one(o, next(s, i));
    return o;
}

bool limit(Order& o) {
    const auto in = [](auto e, auto n) { return static_cast<int>(e) >= 0 && static_cast<int>(e) < static_cast<int>(n); };
    if (!in(o.act, Act::count) || !in(o.thing, Thing::count) || !in(o.where, Where::count) || !in(o.side, Side::count)) return false;
    const auto held = [](float& v, float lo, float hi) { v = v > 0.f && v < 1e6f ? std::clamp(v, lo, hi) : 0.f; }; // (no number: none)
    held(o.every, 2.f, 200.f);
    held(o.around, 5.f, 150.f);
    o.many = std::clamp(o.many, 0, kMost);
    std::erase_if(o.text, [](char c) { return static_cast<unsigned char>(c) < 32 || c == 127; });
    if (o.text.size() > 80) {
        std::size_t n = 80;
        while (n > 0 && (static_cast<unsigned char>(o.text[n]) & 0xC0) == 0x80) --n; // (not in the middle of a letter)
        o.text.resize(n);
    }
    switch (o.act) {
    case Act::none: return false;
    case Act::row:
    case Act::one:
    case Act::fill: return o.thing != Thing::none;
    case Act::remove: return o.thing == Thing::chosen ? false : o.thing != Thing::none || o.where == Where::selected;
    case Act::go:
    case Act::line: return !o.text.empty();
    default: return true;
    }
}

Reading read(const std::string& typed) {
    Reading r;
    std::string s = typed;
    if (s.size() > kLongest) {
        std::size_t n = kLongest;
        while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
        s.resize(n);
    }
    std::string quoted;
    const Words v = words(s, quoted);
    if (v.empty()) return r.why = Why::empty, r;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (is(v[i].w, kNot)) return r.why = Why::negated, r;
        // ("no" is Spanish for not, and Portuguese for "in the")
        if (v[i].w == "no" && i + 1 < v.size() && (verb_of(v[i + 1].w) != Verb::none || is(v[i + 1].w, "me lo la los las se quiero pong* hag*"))) return r.why = Why::negated, r;
    }
    for (std::size_t i = 0; i + 1 < v.size() && i < 3; ++i) // "¿qué podés hacer?", "what can you do"
        if (is(v[i].w, "que what was") && is(v[i + 1].w, "pode* pued* can kann* sabe* voce")) {
            Order o;
            o.act = Act::help;
            r.orders.push_back(o);
            return r;
        }
    // each verb begins an order; a place's name, and the words of a stop's, have none
    std::vector<Clause> c;
    c.push_back({s, quoted, {}});
    bool named = false;
    for (const auto& w : v) {
        Verb k = named ? Verb::none : verb_of(w.w);
        // "füge ... hinzu", "mach ... weg", "mach ... rückgängig": the second half of the verb
        if (k != Verb::none && c.back().verb != Verb::none && is(w.w, "hinzu* weg ruckgangig")) {
            if (k != Verb::put) c.back().verb = k;
            k = Verb::none;
        }
        if (k != Verb::none && c.back().verb == Verb::go) k = Verb::none;
        if (k != Verb::none && c.back().verb != Verb::none) c.push_back({s, quoted, {}});
        if (k != Verb::none) c.back().verb = k;
        c.back().v.push_back(w);
        if (!named) c.back().own = c.back().v.size();
        named = named || is(w.w, kNamed);
    }
    for (const auto& q : c) {
        const Why y = read_clause(q, r.orders);
        if (y != Why::none) return r.orders.clear(), r.why = y, r; // (not half of what was asked for)
    }
    if (r.orders.empty()) r.why = Why::unknown;
    return r;
}

int match(const std::string& wanted, const std::string& name) {
    static constexpr const char* kSame[] = {
        "estacion station bahnhof bhf hbf hauptbahnhof estacao gare dworzec stazione nadrazi",
        "terminal busbahnhof zob rodoviaria",
        "plaza platz square praca piazza plac place",
        "hospital krankenhaus klinik klinikum clinica",
        "iglesia kirche church igreja eglise chiesa",
        "escuela schule school escola colegio ecole",
        "aeropuerto airport flughafen aeroporto",
        "puerto port hafen porto harbour harbor",
        "puente bridge brucke ponte pont",
        "parque park parc",
        "centro centre center zentrum stadtmitte",
        "deposito depot betriebshof cochera garage garagem",
        "museo museum museu musee",
        "estadio stadion stadium",
        "mercado markt market marche",
        "ayuntamiento municipalidad rathaus prefeitura mairie",
        "universidad university universitat universidade",
        "cementerio friedhof cemetery cemiterio",
    };
    std::string none;
    const Words a = words(wanted, none), b = words(name, none);
    int hits = 0, asked = 0;
    for (const auto& w : a) {
        if (is(w.w, kSmall)) continue;
        ++asked;
        const char* same = nullptr;
        for (const char* k : kSame)
            if (is(w.w, k)) same = k;
        int best = 0;
        for (const auto& q : b) {
            if (q.w == w.w) best = 10;
            else if (w.w.size() >= 4 && q.w.size() > w.w.size() && q.w.compare(0, w.w.size(), w.w) == 0) best = (std::max)(best, 7);
            else if (same && is(q.w, same)) best = (std::max)(best, 8);
            else if (same) // ("Ostbahnhof", "Marktplatz")
                for (std::string_view l = same; !l.empty();) {
                    const auto sp = l.find(' ');
                    const auto p = l.substr(0, sp);
                    l = sp == l.npos ? std::string_view{} : l.substr(sp + 1);
                    if (p.size() >= 5 && q.w.size() > p.size() && q.w.compare(q.w.size() - p.size(), p.size(), p) == 0) best = (std::max)(best, 6);
                }
        }
        if (best == 0) return 0; // (every word counts)
        hits += best;
    }
    if (asked == 0) return 0;
    return (std::max)(1, hits * 10 / asked - 2 * (std::max)(0, static_cast<int>(b.size()) - asked));
}

std::string brief(const Order& o) {
    static constexpr const char* kActs[] = {"none", "help", "row", "one", "fill", "stop", "bump", "one_way", "both_ways", "remove", "clean", "go", "line", "undo"};
    static constexpr const char* kThings[] = {"", " tree", " lamp", " house", " bench", " bin", " chosen"};
    static constexpr const char* kWheres[] = {"", " here", " street", " block", " selected"};
    static constexpr const char* kWays[] = {"", " left", " right", " both", " turns"};
    std::string s = kActs[static_cast<int>(o.act)];
    s += kThings[static_cast<int>(o.thing)];
    s += kWheres[static_cast<int>(o.where)];
    s += kWays[static_cast<int>(o.side)];
    char b[48];
    if (o.every > 0.f) std::snprintf(b, sizeof b, " every=%g", static_cast<double>(o.every)), s += b;
    if (o.around > 0.f) std::snprintf(b, sizeof b, " around=%g", static_cast<double>(o.around)), s += b;
    if (o.many > 0) std::snprintf(b, sizeof b, " many=%d", o.many), s += b;
    if (o.shelter) s += " shelter";
    return s;
}

} // namespace omsi::assistant

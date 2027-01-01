// "Asistente": what is understood of a request (map_assistant.hpp). No arguments: every phrase of the table. With a phrase:
// what comes of it.
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include "omsi/map_assistant.hpp"

namespace as = omsi::assistant;

namespace {

struct Case {
    const char* said;
    const char* is; // the orders, " + " between them, "| text" behind; "?why" when nothing is done
};
constexpr Case kCases[] = {
    // the ones of the request itself
    {"poné árboles a los dos lados de esta calle", "row tree street both"},
    {"agregá una parada acá", "stop here"},
    {"llená esta manzana de casas", "fill house block"},
    {"borrá los objetos repetidos", "clean"},
    {"llevame a la estación", "go | estación"},
    {"generá la línea 102", "line | 102"},
    // Spanish
    {"Poné 10 árboles a la izquierda", "row tree street left many=10"},
    {"poner faroles cada 25 metros a la derecha de la calle", "row lamp street right every=25"},
    {"quiero que pongas árboles y faroles alternados en esta calle cada 12 m", "row tree street turns every=12 + row lamp street turns every=12"},
    {"plantá un árbol acá", "one tree here many=1"},
    {"Plantá 30 árboles acá", "fill tree here many=30"},
    {"agregá una parada con refugio acá llamada Plaza Mitre", "stop here shelter | Plaza Mitre"},
    {"poneme una parada \"Av. San Martín y Belgrano\" aquí", "stop here | Av. San Martín y Belgrano"},
    {"llená este terreno de árboles", "fill tree block"},
    {"rellená la manzana con edificios", "fill house block"},
    {"poné casas a los costados de la avenida", "row house street both"},
    {"borrá los árboles de esta calle", "remove tree street"},
    {"sacá los tachos en un radio de 40 metros", "remove bin around=40"},
    {"eliminá lo seleccionado", "remove selected"},
    {"limpiá el mapa", "clean"},
    {"limpiá los objetos duplicados", "clean"},
    {"andá a Fabiano Basso", "go | Fabiano Basso"},
    {"mostrame dónde está el hospital, por favor", "go | hospital"},
    {"crear la línea 24 Coastliner", "line | 24 Coastliner"},
    {"generá el colectivo 60 de Buenos Aires", "line | 60"},
    {"hacé esta calle de mano única", "one_way street"},
    {"convertí la calle en doble mano", "both_ways street"},
    {"poné un lomo de burro acá", "bump here"},
    {"poné este objeto a los dos lados de la calle cada 8 metros", "row chosen street both every=8"},
    {"poné árboles a los dos lados y agregá una parada acá", "row tree street both + stop here"},
    {"deshacé", "undo"},
    {"¿qué podés hacer?", "help"},
    {"ayuda", "help"},
    {"no borres los árboles", "?negated"},
    {"no pongas casas acá", "?negated"},
    {"borrá las paradas de esta calle", "?stops"},
    {"borrá", "?thing"},
    {"generá la línea", "?number"},
    {"llevame", "?place"},
    {"hola, ¿cómo estás?", "?unknown"},
    {"árboles", "?unknown"},
    {"   ", "?empty"},
    // English
    {"put trees on both sides of this street", "row tree street both"},
    {"add a bus stop here", "stop here"},
    {"Fill this block with houses", "fill house block"},
    {"delete duplicate objects", "clean"},
    {"take me to the station", "go | station"},
    {"generate line 102", "line | 102"},
    {"place street lights every 30 m on the left side", "row lamp street left every=30"},
    {"plant 15 trees along this road", "row tree street many=15"},
    {"add a shelter stop here called Central Park", "stop here shelter | Central Park"},
    {"remove the benches within 20 meters", "remove bench around=20"},
    {"delete the trees on this street", "remove tree street"},
    {"remove the selected objects", "remove selected"},
    {"make this street one way", "one_way street"},
    {"make this road two way", "both_ways street"},
    {"put a speed bump here", "bump here"},
    {"put the object from the catalogue on both sides of the road every 10 metres", "row chosen street both every=10"},
    {"go to Bauernhof", "go | Bauernhof"},
    {"don't delete the trees", "?negated"},
    {"undo", "undo"},
    {"what can you do?", "help"},
    {"put traffic lights here", "?thing"},
    {"put trees on both sides of the street and add a bus stop here", "row tree street both + stop here"},
    // Portuguese
    {"coloque árvores dos dois lados desta rua", "row tree street both"},
    {"adicione um ponto de ônibus aqui", "stop here"},
    {"preencha este quarteirão com casas", "fill house block"},
    {"apague os objetos repetidos", "clean"},
    {"me leve para a estação", "go | estação"},
    {"gere a linha 102", "line | 102"},
    {"põe postes de luz a cada 30 metros no lado esquerdo", "row lamp street left every=30"},
    {"ponha um ponto com abrigo aqui chamado Praça da Sé", "stop here shelter | Praça da Sé"},
    {"remova as árvores desta rua", "remove tree street"},
    {"faça esta rua de mão única", "one_way street"},
    {"coloque uma lombada aqui", "bump here"},
    {"não apague as árvores", "?negated"},
    {"desfazer", "undo"},
    {"ajuda", "help"},
    // German
    {"Setze Bäume auf beiden Seiten dieser Straße", "row tree street both"},
    {"Füge hier eine Haltestelle hinzu", "stop here"},
    {"Fülle diesen Block mit Häusern", "fill house block"},
    {"Lösche doppelte Objekte", "clean"},
    {"Bring mich zum Bahnhof", "go | Bahnhof"},
    {"Erzeuge die Linie 102", "line | 102"},
    {"Stelle alle 25 Meter Laternen auf der rechten Seite auf", "row lamp street right every=25"},
    {"Pflanze 20 Bäume entlang der Straße", "row tree street many=20"},
    {"Füge hier eine Haltestelle mit Wartehäuschen namens Rathausplatz hinzu", "stop here shelter | Rathausplatz"},
    {"Entferne die Bäume an dieser Straße", "remove tree street"},
    {"Mach diese Straße zur Einbahnstraße", "one_way street"},
    {"Lösche die Bäume nicht", "?negated"},
    {"Mach das rückgängig", "undo"},
    {"Zeig mir das Krankenhaus", "go | Krankenhaus"},
    {"Hilfe", "help"},
    // what it does not do is not taken for something else
    {"mové los árboles de esta calle", "?unknown"},
    {"cambiá los árboles de esta calle por pinos", "?unknown"},
    {"rotate the houses on this street", "?unknown"},
    {"poné semáforos en el cruce", "?thing"},
    {"poné una rotonda acá", "?thing"},
    {"borrá todo", "?thing"},
    {"replace the trees on this street", "?unknown"},
    // said otherwise
    {"necesito farolas en esta avenida", "row lamp street"},
    {"trees on the left of the road, please", "row tree street left"},
    {"quiero ir a Plaza Mitre", "go | Plaza Mitre"},
    {"poner bancos cada 50m en la vereda derecha", "row bench street right every=50"},
    {"add five houses here", "fill house here many=5"},
    {"remove all the trees around here within 30 m", "remove tree here around=30"},
    {"agregá una parada acá llamada Calle 7 y borrá", "stop here | Calle 7 y borrá"},
    {"Entferne alle Bäume hier im Umkreis von 30 Metern", "remove tree here around=30"},
    {"encha este terreno de árvores", "fill tree block"},
    {"change this street to one way", "one_way street"},
    // measures out of bounds
    {"poné árboles cada 0.1 metros a los dos lados", "row tree street both every=2"},
    {"poné 99999 árboles a los dos lados", "row tree street both many=300"},
    {"borrá los árboles en un radio de 5000 metros", "remove tree around=150"},
};

struct Found {
    const char *wanted, *name;
    bool yes;
};
constexpr Found kFound[] = {
    {"estación", "Hauptbahnhof", true},          {"la estación", "La Spezia Stazione", true}, {"station", "Ostbahnhof Nord", true}, {"plaza", "Marktplatz", true},
    {"Fabiano Basso", "21 Fabiano Basso", true}, {"fabiano", "Fabiano Alto", true},           {"hospital", "Krankenhaus West", true}, {"hospital", "Rathaus", false},
    {"Plaza Mitre", "Plaza San Martín", false},  {"estacion", "Estación Retiro", true},
};

const char* why_word(as::Why w) {
    static constexpr const char* k[] = {"none", "empty", "unknown", "negated", "thing", "number", "place", "stops"};
    return k[static_cast<int>(w)];
}
std::string said(const std::string& s) {
    const auto r = as::read(s);
    if (r.orders.empty()) return std::string("?") + why_word(r.why);
    std::string o;
    for (const auto& x : r.orders) {
        if (!o.empty()) o += " + ";
        o += as::brief(x);
        if (!x.text.empty()) o += " | " + x.text;
    }
    return o;
}

} // namespace

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    if (argc > 1) return std::printf("%s\n", said(argv[1]).c_str()), 0;
    int bad = 0;
    for (const auto& c : kCases)
        if (const auto is = said(c.said); is != c.is) ++bad, std::printf("MAL  %s\n     espera: %s\n     da:     %s\n", c.said, c.is, is.c_str());
    for (const auto& f : kFound)
        if (const int m = as::match(f.wanted, f.name); (m > 0) != f.yes) ++bad, std::printf("MAL  %s / %s: %d\n", f.wanted, f.name, m);
    // whatever is typed: no crash, and nothing out of bounds
    unsigned seed = 7;
    for (int i = 0; i < 20000; ++i) {
        std::string s;
        for (int n = 0; n < 40; ++n) seed = seed * 1664525u + 1013904223u, s += static_cast<char>(seed >> 24);
        if (i % 2) s = std::string(kCases[static_cast<std::size_t>(i) % std::size(kCases)].said) + s;
        for (auto o : as::read(s).orders)
            if (const auto was = as::brief(o); !as::limit(o) || as::brief(o) != was || o.text.size() > 80) ++bad, std::printf("MAL  azar %d\n", i);
    }
    std::printf("%zu frases, %zu nombres: %s\n", std::size(kCases), std::size(kFound), bad ? "HAY ERRORES" : "todo bien");
    return bad ? 1 : 0;
}

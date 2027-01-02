// mcp_test: what Feditor answers to an AI that connects (omsi/mcp.hpp), without network nor editor, and what it takes from
// a model's answer (omsi/assistant_model.hpp). Prints each failure; 0 = all well.
#include <cstdio>
#include <random>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include "omsi/assistant_model.hpp"
#endif
#include "omsi/mcp.hpp"

using namespace omsi;
using mcp::Json;

static int s_bad = 0, s_done = 0;
static void is(bool ok, const char* what, const std::string& got = {}) {
    ++s_done;
    if (!ok) ++s_bad, std::printf("MAL: %s %s\n", what, got.substr(0, 300).c_str());
}
static std::string s_called;
static mcp::Answer call(const std::string& tool, const Json& a) {
    s_called = tool + " " + bng::json_write_compact(a);
    if (tool == "get_picture") return {true, {}, "QUJD"};
    return {tool != "redo", "hecho", {}};
}
struct Got {
    int status = 0;
    Json j;
    int error() const { return j.get("error").get("code").as_int(); }
    const Json& result() const { return j.get("result"); }
};
static Got ask(const std::string& m, const mcp::Headers* h = nullptr) {
    s_called.clear();
    const auto r = mcp::handle(m, h, call);
    Got g;
    g.status = r.status;
    if (!r.body.empty()) is(bng::json_parse(r.body, g.j).ok && r.body.find('\n') == std::string::npos, "una sola linea de JSON", r.body);
    return g;
}
static std::string modern(const std::string& method, const std::string& more = {}, const std::string& version = "2026-07-28") {
    return R"({"jsonrpc":"2.0","id":7,"method":")" + method + R"(","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":")" + version + R"(","io.modelcontextprotocol/clientCapabilities":{}})" + more + "}}";
}

int main() {
    // the list of tools holds together
    is(mcp::tools().size() == 45, "45 herramientas", std::to_string(mcp::tools().size()));
    for (const auto& t : mcp::tools().items()) is(!t.get("name").as_string().empty() && !t.get("description").as_string().empty() && t.get("inputSchema").get("type").as_string() == "object", "herramienta", t.get("name").as_string());

    { // the revision of now, by HTTP
        const mcp::Headers h{"2026-07-28", "server/discover", ""};
        const auto g = ask(modern("server/discover"), &h);
        is(g.status == 200 && g.result().get("resultType").as_string() == "complete" && g.result().get("supportedVersions")[0].as_string() == "2026-07-28" && g.result().get("capabilities").get("tools").is_object(), "server/discover");
        is(g.j.get("id").as_int() == 7, "el mismo id");
        const mcp::Headers l{"2026-07-28", "tools/list", ""};
        is(ask(modern("tools/list"), &l).result().get("tools").size() == mcp::tools().size(), "tools/list");
        const mcp::Headers c{"2026-07-28", "tools/call", "undo"};
        is(ask(modern("tools/call", R"(,"name":"undo","arguments":{"steps":2})"), &c).result().get("content")[0].get("text").as_string() == "hecho" && s_called == R"(undo {"steps":2})", "tools/call", s_called);
        const mcp::Headers other{"2026-07-28", "tools/call", "redo"};
        auto e = ask(modern("tools/call", R"(,"name":"undo","arguments":{})"), &other);
        is(e.status == 400 && e.error() == -32020 && s_called.empty(), "Mcp-Name distinto");
        const mcp::Headers old{"2025-11-25", "tools/list", ""};
        is(ask(modern("tools/list"), &old).error() == -32020, "version de la cabecera distinta");
        const mcp::Headers far_{"2031-01-01", "tools/list", ""};
        e = ask(modern("tools/list", {}, "2031-01-01"), &far_);
        is(e.status == 400 && e.error() == -32022 && e.j.get("error").get("data").get("requested").as_string() == "2031-01-01", "version que no existe");
        const mcp::Headers un{"2026-07-28", "resources/list", ""};
        e = ask(modern("resources/list"), &un);
        is(e.status == 404 && e.error() == -32601, "metodo desconocido");
        e = ask(R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":{}})", &l);
        is(e.status == 400 && e.error() == -32602, "sin _meta");
    }
    { // the programs of before
        auto g = ask(R"({"jsonrpc":"2.0","id":"a","method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"x","version":"1"}}})");
        is(g.result().get("protocolVersion").as_string() == "2025-06-18" && g.result().get("serverInfo").get("name").as_string() == "feditor" && !g.result().find("resultType") && g.j.get("id").as_string() == "a", "initialize");
        is(ask(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"1.0"}})").result().get("protocolVersion").as_string() == "2025-11-25", "initialize con otra version");
        g = ask(R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
        is(g.status == 202 && g.j.is_null(), "aviso sin respuesta");
        is(ask(R"({"jsonrpc":"2.0","id":2,"method":"ping"})").result().is_object(), "ping");
        const mcp::Headers h{"2025-11-25", "", ""};
        is(ask(R"({"jsonrpc":"2.0","id":3,"method":"tools/list"})", &h).result().get("tools").size() == mcp::tools().size(), "tools/list de antes");
        const mcp::Headers none;
        is(ask(R"({"jsonrpc":"2.0","id":3,"method":"tools/list"})", &none).status == 200, "sin cabecera de version");
        g = ask(R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"get_picture"}})");
        is(g.result().get("content")[0].get("type").as_string() == "image" && g.result().get("content").size() == 1, "imagen");
        is(ask(R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"redo"}})").result().get("isError").as_bool(), "isError");
        is(ask(R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"format_disk"}})").error() == -32602 && s_called.empty(), "herramienta que no existe");
        is(ask("{").error() == -32700 && ask("[]").error() == -32600, "JSON roto");
    }
    { // arguments out of their limits never get to the editor
        const auto bad = [](const char* tool, const char* args) {
            const auto g = ask(std::string(R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":")") + tool + R"(","arguments":)" + args + "}}");
            is(s_called.empty() && g.result().get("isError").as_bool() && !g.result().get("content")[0].get("text").as_string().empty(), tool, args);
        };
        bad("undo", R"({"steps":0})"), bad("undo", R"({"steps":1.5})"), bad("undo", R"({"steps":"1"})"), bad("undo", R"({"stepz":1})"), bad("undo", "[1]");
        bad("add_objects", "{}"), bad("add_objects", R"({"objects":[]})"), bad("add_objects", R"({"objects":[{"file":"a","x":1}]})"), bad("add_objects", R"({"objects":[{"file":"a","x":1,"y":1e9}]})");
        bad("place_along_street", R"({"thing":"bomb"})"), bad("place_along_street", R"({"thing":"tree","every":0.1})"), bad("draw_street", R"({"points":[{"x":1,"y":2}]})");
        bad("shape_ground", R"({"how":"raise","radius":10})"), bad("shape_ground", R"({"how":"raise","radius":2,"points":[{"x":1,"y":2}]})"), bad("shape_ground", R"({"how":"explode","radius":10,"points":[{"x":1,"y":2}]})");
        bad("paint_ground", R"({"texture":0,"radius":5,"points":[{"x":1,"y":2}]})"), bad("set_scene", R"({"hour":25})"), bad("set_scene", R"({"weather":"lava"})"), bad("set_scene", R"({"month":13})");
        bad("put_vehicle", "{}"), bad("start_line", R"({"line":""})"), bad("control_vehicle", R"({"action":"explode"})");
        std::string many = R"({"objects":[1)";
        for (int i = 2; i <= 301; ++i) many += "," + std::to_string(i);
        bad("delete", (many + "]}").c_str());
        bad("make_building", R"({"name":"a","width":10})"), bad("make_building", R"({"name":"a","width":10,"depth":8,"floors":999})"), bad("make_building", R"({"name":"a","width":10,"depth":8,"roof":{"kind":"dome"}})"), bad("make_building", R"({"name":"a","width":10,"depth":8,"walls":{"windows":{"width":99}}})");
        bad("make_building", R"({"name":"a","width":10,"depth":8,"wings":[{"width":3,"depth":3,"front":{"doors":[{"color":"#12"}]}}]})"), bad("add_details", R"({"name":"a","object":3,"details":[{"kind":"gun"}]})"), bad("tune_vehicle", R"({"file":"a","name":"b","changes":[]})"), bad("drive_test", R"({"seconds":100000})"), bad("make_map", R"({"name":"a b","latitude":99})");
        is(ask(R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"make_building","arguments":{"name":"Casa","width":10,"depth":8,"x":1,"y":2,"roof":{"kind":"hip","color":"#803020"},"walls":{"material":"brick","windows":{"each_floor":2}},"front":{"doors":[{"at":0.3}]},"wings":[{"wing_x":8,"width":4,"depth":4,"roof":{"kind":"flat"}}],"details":[{"kind":"box","z":5}]}}})").status == 200 && s_called.rfind("make_building ", 0) == 0, "make_building bien", s_called);
        is(bng::json_write_compact(mcp::tools()).find("\"@\"") == std::string::npos, "sin piezas por poner");
        is(ask(R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"delete","arguments":{"objects":[1,2]}}})").status == 200 && s_called == R"(delete {"objects":[1,2]})", "delete bien", s_called);
    }
    is(mcp::clean_utf8("a\xC3\xB1o \xF1 \xE2\x82") == "a\xC3\xB1o ? ??", "UTF-8 roto");
    is(mcp::base64("") == "" && mcp::base64("f") == "Zg==" && mcp::base64("fo") == "Zm8=" && mcp::base64("foo") == "Zm9v" && mcp::base64("foobar") == "Zm9vYmFy", "base64");

#ifdef _WIN32 // (its file asks by WinHTTP: src/test/linux_tests.sh leaves it out)
    { // a model: only the orders there are, within their limits
        namespace a = omsi::assistant;
        auto r = a::read_model("```json\n{\"orders\":[{\"act\":\"row\",\"thing\":\"tree\",\"side\":\"both\",\"every\":15}]}\n```");
        is(r.orders.size() == 1 && r.orders[0].act == a::Act::row && r.orders[0].thing == a::Thing::tree && r.orders[0].side == a::Side::both && r.orders[0].every == 15.f, "pedido de un modelo");
        r = a::read_model(R"({"orders":[{"act":"format","thing":"tree"},{"act":"row"},{"act":"fill","thing":"house","many":99999,"around":1e30},{"act":"stop","text":"A\nB"}]})");
        is(r.orders.size() == 2 && r.orders[0].many == a::kMost && r.orders[0].around == 0.f && r.orders[1].text == "AB", "lo que sobra queda afuera", std::to_string(r.orders.size()));
        is(a::read_model("no sé").orders.empty() && a::read_model(R"({"orders":[]})").why == a::Why::unknown && a::read_model(R"({"orders":7})").orders.empty(), "sin pedidos");
        is(a::address_of("http://localhost:11434/v1") == a::Address::fine && a::address_of("https://api.example.com/v1") == a::Address::fine && a::address_of("http://127.0.0.1:1234/v1/") == a::Address::fine, "direcciones buenas");
        is(a::address_of("http://example.com/v1") == a::Address::open && a::address_of("http://localhost.example.com/v1") == a::Address::open && a::address_of("") == a::Address::empty && a::address_of("hola") == a::Address::bad && a::address_of("https://u:p@example.com/") == a::Address::bad, "direcciones malas");
        const auto body = a::model_body({"https://api.example.com/v1", "m", "SECRETA"}, "arboles \"ya\"", "1 streets, 0 objects");
        Json j;
        is(bng::json_parse(body, j).ok && j.get("messages").size() == 2 && j.get("model").as_string() == "m" && body.find("SECRETA") == std::string::npos, "lo que se manda", body);
    }
#endif
    { // what takes long: told how it goes, and stopped halfway
        using namespace std::chrono_literals;
        std::vector<std::string> sent;
        std::atomic<bool> stop{false};
        int asked = 0, ended = 0;
        const mcp::Line line{[&](const std::string& m) { sent.push_back(m); }, [&] { return stop.load(); }};
        const mcp::LongCall slow = [&](const std::string&, const Json&, const mcp::Flow& f) {
            return mcp::turns([&](int turn, const std::string& ticket, bool over) {
                ++asked;
                if (over) return ++ended, mcp::Answer{};
                is(turn == 0 ? ticket.empty() : ticket == "T", "el turno trae su ficha", ticket);
                mcp::Answer a;
                a.again = turn < 4, a.ticket = "T", a.text = "listo", a.done = turn == 2 ? 1 : turn * 10, a.total = 40, a.said = "mosaico " + std::to_string(turn);
                return a;
            }, f, 350ms);
        };
        const auto go = [&](const std::string& body) { return sent.clear(), asked = ended = 0, mcp::handle(body, nullptr, slow, line); };
        mcp::Reply r;
        const auto with = [&](const std::string& token, const std::string& way) {
            return way == "new" ? R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{})" + token + R"(},"name":"undo"}})"
                                : R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"_meta":{"x":1)" + token + R"(},"name":"undo"}})";
        };
        for (const char* way : {"new", "old"}) {
            r = go(with(R"(,"progressToken":"p-1")", way));
            double last = -1;
            bool up = true;
            for (const auto& m : sent) {
                Json j;
                is(bng::json_parse(m, j).ok && !j.find("id") && j.get("method").as_string() == "notifications/progress" && j.get("params").get("progressToken").as_string() == "p-1" && j.get("params").get("total").as_number() == 40, "aviso de avance", m);
                up = up && j.get("params").get("progress").as_number() > last, last = j.get("params").get("progress").as_number();
            }
            is(sent.size() == 4 && up && r.status == 200 && asked == 5, "avance que siempre sube", std::to_string(sent.size()));
            r = go(with(R"(,"progressToken":9)", way));
            is(sent.size() == 4 && sent[0].find("\"progressToken\":9,") != std::string::npos, "ficha de avance con número", sent.empty() ? "" : sent[0]);
            r = go(with("", way));
            is(sent.empty() && r.status == 200, "sin pedirlo no se avisa");
        }
        std::thread t([&] { std::this_thread::sleep_for(500ms), stop = true; });
        r = go(with(R"(,"progressToken":9)", "old"));
        t.join();
        is(r.status == 499 && r.body.empty() && ended == 1 && asked <= 4, "cancelado: no contesta nada y se corta", std::to_string(asked));

        mcp::Calls calls;
        const auto a = calls.open("4"), b = calls.open("\"x\""), c = calls.open("\"x\"");
        is(calls.cancel(mcp::cancelled(R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":4,"reason":"ya no"}})")) && *a, "cancelar por su número");
        is(!calls.cancel("\"x\"") && !*b && !*c, "dos iguales: ninguno");
        calls.shut("\"x\"", b);
        is(calls.cancel("\"x\"") && *c && !*b && !calls.cancel("99") && !calls.cancel(""), "el que queda");
        is(mcp::cancelled(R"({"jsonrpc":"2.0","id":1,"method":"notifications/cancelled","params":{"requestId":4}})").empty() && mcp::cancelled("{").empty() && mcp::id_of(R"({"id":"a","method":"ping"})") == "\"a\"" && mcp::id_of("[]").empty(), "quién es quién");
        is(mcp::header_text("undo") == "undo" && mcp::header_text("=?base64?SGVsbG8sIOS4lueVjA==?=") == "Hello, \xE4\xB8\x96\xE7\x95\x8C" && mcp::header_text("=?base64?$$?=").empty(), "cabecera en base64", mcp::header_text("=?base64?SGVsbG8sIOS4lueVjA==?="));
        const mcp::Headers h{"2026-07-28", "tools/call", "=?base64?dW5kbw==?="};
        is(ask(modern("tools/call", R"(,"name":"undo","arguments":{})"), &h).status == 200, "Mcp-Name en base64");

        mcp::Events e;
        std::string d;
        std::vector<std::string> got;
        for (const char ch : std::string(": hola\n\ndata: {\"a\":1}\n\nevent: message\r\ndata: uno\r\ndata: dos\r\n\r\ndata: a med")) {
            e.feed(std::string_view(&ch, 1));
            while (e.next(d)) got.push_back(d);
        }
        is(got.size() == 2 && got[0] == "{\"a\":1}" && got[1] == "uno\ndos", "respuesta por partes", std::to_string(got.size()));
    }
    { // whatever comes, an answer and no crash
        std::mt19937 rng(48);
        const std::string seed = modern("tools/call", R"(,"name":"add_objects","arguments":{"objects":[{"file":"a","x":1,"y":2}]})");
        for (int i = 0; i < 20000; ++i) {
            std::string s = seed;
            for (unsigned k = 0, n = 1 + rng() % 6; k < n && !s.empty(); ++k) {
                const std::size_t at = rng() % s.size();
                if (rng() % 2) s[at] = static_cast<char>(rng());
                else s.erase(at, 1 + rng() % 9);
            }
            (void)mcp::handle(s, nullptr, call);
#ifdef _WIN32
            (void)omsi::assistant::read_model(s);
#endif
        }
        is(true, "basura");
    }
    std::printf("%d pruebas, %d mal\n", s_done, s_bad);
    return s_bad ? 1 : 0;
}

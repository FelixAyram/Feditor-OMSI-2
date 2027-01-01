// mcp_test: what Feditor answers to an AI that connects (omsi/mcp.hpp), without network nor editor, and what it takes from
// a model's answer (omsi/assistant_model.hpp). Prints each failure; 0 = all well.
#include <cstdio>
#include <random>
#include <string>

#include "omsi/assistant_model.hpp"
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
    is(mcp::tools().size() == 22, "22 herramientas", std::to_string(mcp::tools().size()));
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
        std::string many = R"({"objects":[1)";
        for (int i = 2; i <= 301; ++i) many += "," + std::to_string(i);
        bad("delete", (many + "]}").c_str());
        is(ask(R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"delete","arguments":{"objects":[1,2]}}})").status == 200 && s_called == R"(delete {"objects":[1,2]})", "delete bien", s_called);
    }
    is(mcp::clean_utf8("a\xC3\xB1o \xF1 \xE2\x82") == "a\xC3\xB1o ? ??", "UTF-8 roto");
    is(mcp::base64("") == "" && mcp::base64("f") == "Zg==" && mcp::base64("fo") == "Zm8=" && mcp::base64("foo") == "Zm9v" && mcp::base64("foobar") == "Zm9vYmFy", "base64");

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
            (void)omsi::assistant::read_model(s);
        }
        is(true, "basura");
    }
    std::printf("%d pruebas, %d mal\n", s_done, s_bad);
    return s_bad ? 1 : 0;
}

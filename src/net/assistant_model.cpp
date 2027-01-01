#include "omsi/assistant_model.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <vector>

#include "beamng/bng_json.hpp"
#include "omsi/mcp.hpp"
#include "omsi/utf8_win32.hpp"

namespace omsi::assistant {
namespace {

using Json = bng::JsonValue;

constexpr const char* kActs[] = {"none", "help", "row", "one", "fill", "stop", "bump", "one_way", "both_ways", "remove", "clean", "go", "line", "undo"};
constexpr const char* kThings[] = {"none", "tree", "lamp", "house", "bench", "bin", "chosen"};
constexpr const char* kWheres[] = {"unsaid", "here", "street", "block", "selected"};
constexpr const char* kSides[] = {"unsaid", "left", "right", "both", "turns"};
static_assert(std::size(kActs) == static_cast<std::size_t>(Act::count) && std::size(kThings) == static_cast<std::size_t>(Thing::count) &&
              std::size(kWheres) == static_cast<std::size_t>(Where::count) && std::size(kSides) == static_cast<std::size_t>(Side::count));

constexpr const char* kSystem =
    "You turn a request about a map in the OMSI 2 map editor into JSON. Answer only with JSON: {\"orders\":[...]}. "
    "Each order: {\"act\":..., \"thing\":..., \"where\":..., \"side\":..., \"every\":metres, \"around\":metres, \"many\":number, \"shelter\":true|false, \"text\":...}; leave out what does not apply. "
    "act: row (things along a street), one (a single thing at the spot), fill (things all over a block), stop (a bus stop; text is its name), bump (a speed hump), one_way, both_ways (the chosen street), "
    "remove (delete things), clean (delete duplicates), go (move the view to the place named in text), line (open the generator with the bus line in text), undo, help. "
    "thing: tree, lamp, house, bench, bin, chosen (the object picked in the catalogue). where: here, street, block, selected. side: left, right, both, turns (one side and then the other). "
    "If the request is none of these, or says not to do something, answer {\"orders\":[]}. Never invent names or numbers that are not in the request.";

Json text(std::string s) { return Json::make_string(std::move(s)); }

template <std::size_t N>
int which(const char* const (&names)[N], const Json& v) {
    for (std::size_t i = 0; v.is_string() && i < N; ++i)
        if (v.as_string() == names[i]) return static_cast<int>(i);
    return -1;
}

struct Handle {
    HINTERNET h = nullptr;
    explicit Handle(HINTERNET k) : h(k) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
};
struct Where_to {
    std::wstring host, path;
    INTERNET_PORT port = 0;
    bool https = false, here = false;
};
bool split(const std::string& url, Where_to& w) {
    const std::wstring u = omsi::utf8_to_wide(url);
    wchar_t host[256]{}, path[1024]{}, user[64]{}, extra[64]{};
    URL_COMPONENTS c{};
    c.dwStructSize = sizeof c;
    c.lpszHostName = host, c.dwHostNameLength = static_cast<DWORD>(std::size(host));
    c.lpszUrlPath = path, c.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    c.lpszUserName = user, c.dwUserNameLength = static_cast<DWORD>(std::size(user));
    c.lpszExtraInfo = extra, c.dwExtraInfoLength = static_cast<DWORD>(std::size(extra));
    if (!WinHttpCrackUrl(u.c_str(), static_cast<DWORD>(u.size()), 0, &c) || !host[0] || user[0] || extra[0]) return false;
    w.host = host, w.path = path, w.port = c.nPort, w.https = c.nScheme == INTERNET_SCHEME_HTTPS;
    while (!w.path.empty() && w.path.back() == L'/') w.path.pop_back();
    w.here = _wcsicmp(host, L"localhost") == 0 || wcscmp(host, L"127.0.0.1") == 0 || wcscmp(host, L"[::1]") == 0 || wcscmp(host, L"::1") == 0;
    return true;
}

int post(const Where_to& w, const std::string& key, const std::string& body, std::string& answer) { // its HTTP status (0: not reached)
    const Handle s(WinHttpOpen(L"Feditor", w.here ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!s.h) return 0;
    WinHttpSetTimeouts(s.h, 10000, 10000, 30000, 180000); // (a model that is being read from the disk takes its time)
    const Handle c(WinHttpConnect(s.h, w.host.c_str(), w.port, 0));
    const Handle r(c.h ? WinHttpOpenRequest(c.h, L"POST", (w.path + L"/chat/completions").c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, w.https ? WINHTTP_FLAG_SECURE : 0) : nullptr);
    if (!r.h) return 0;
    DWORD no = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES; // (the key goes to that address and no other)
    WinHttpSetOption(r.h, WINHTTP_OPTION_DISABLE_FEATURE, &no, sizeof no);
    std::wstring head = L"Content-Type: application/json\r\n";
    if (!key.empty()) head += L"Authorization: Bearer " + omsi::utf8_to_wide(key) + L"\r\n";
    const bool sent = WinHttpSendRequest(r.h, head.c_str(), static_cast<DWORD>(-1), const_cast<char*>(body.data()), static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0) && WinHttpReceiveResponse(r.h, nullptr);
    SecureZeroMemory(head.data(), head.size() * sizeof(wchar_t));
    if (!sent) return 0;
    DWORD status = 0, n = sizeof status;
    WinHttpQueryHeaders(r.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &n, WINHTTP_NO_HEADER_INDEX);
    std::vector<char> b(16384);
    while (answer.size() < 1024u * 1024 && WinHttpReadData(r.h, b.data(), static_cast<DWORD>(b.size()), &n) && n > 0) answer.append(b.data(), n);
    return static_cast<int>(status);
}

} // namespace

Address address_of(const std::string& url) {
    if (url.empty()) return Address::empty;
    Where_to w;
    if (!split(url, w)) return Address::bad;
    return w.https || w.here ? Address::fine : Address::open;
}

std::string model_body(const Model& m, const std::string& request, const std::string& chosen, bool json_mode) {
    const auto says = [](const char* who, std::string what) {
        Json j = Json::make_object();
        j.set("role", text(who));
        j.set("content", text(std::move(what)));
        return j;
    };
    Json all = Json::make_array();
    all.push_back(says("system", kSystem));
    all.push_back(says("user", "Chosen on the map: " + chosen + ".\nRequest: " + request.substr(0, kLongest)));
    Json j = Json::make_object();
    j.set("model", text(m.name));
    j.set("messages", std::move(all));
    j.set("stream", Json::make_bool(false));
    if (json_mode) {
        Json f = Json::make_object();
        f.set("type", text("json_object"));
        j.set("response_format", std::move(f));
    }
    return omsi::mcp::clean_utf8(bng::json_write_compact(j));
}

Reading read_model(const std::string& answer) {
    Reading r;
    r.why = Why::unknown;
    Json j;
    const auto a = answer.find('{'), b = answer.rfind('}'); // (some put words round it)
    if (a == answer.npos || b == answer.npos || b < a || !bng::json_parse(std::string_view(answer).substr(a, b - a + 1), j).ok) return r;
    const auto metres = [](const Json& v) {
        const double d = v.as_number();
        return std::isfinite(d) && d > 0.0 && d < 1e6 ? static_cast<float>(d) : 0.f;
    };
    for (const auto& q : j.get("orders").items()) {
        if (r.orders.size() >= 6 || !q.is_object()) break;
        Order o;
        const int act = which(kActs, q.get("act")), thing = which(kThings, q.get("thing")), where = which(kWheres, q.get("where")), side = which(kSides, q.get("side"));
        if (act <= 0) continue;
        o.act = static_cast<Act>(act);
        if (thing > 0) o.thing = static_cast<Thing>(thing);
        if (where > 0) o.where = static_cast<Where>(where);
        if (side > 0) o.side = static_cast<Side>(side);
        o.every = metres(q.get("every")), o.around = metres(q.get("around"));
        o.many = static_cast<int>((std::min)(metres(q.get("many")), static_cast<float>(kMost)));
        o.shelter = q.get("shelter").as_bool();
        o.text = omsi::mcp::clean_utf8(q.get("text").as_string());
        if (limit(o)) r.orders.push_back(std::move(o));
    }
    if (!r.orders.empty()) r.why = Why::none;
    return r;
}

ModelSaid ask_model(const Model& m, const std::string& request, const std::string& chosen) {
    ModelSaid said;
    Where_to w;
    if (address_of(m.url) != Address::fine || !split(m.url, w)) return said.error = "address", said;
    std::string answer;
    int status = post(w, m.key, model_body(m, request, chosen), answer);
    if (status == 400) { // (some do not have that mode: the instructions ask for the same)
        answer.clear();
        status = post(w, m.key, model_body(m, request, chosen, false), answer);
    }
    Json j;
    if (status != 200) return said.error = status == 0 ? "no answer" : "HTTP " + std::to_string(status), said;
    if (!bng::json_parse(answer, j).ok || j.get("choices").size() == 0) return said.error = "JSON", said;
    said.reading = read_model(j.get("choices")[0].get("message").get("content").as_string());
    return said;
}

} // namespace omsi::assistant

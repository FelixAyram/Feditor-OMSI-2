#pragma once
// Just enough of JSON to read a map server's answer as it goes, without keeping it.
#include <cstdlib>
#include <string>

namespace omsi::routegen {

struct Json {
    const char *p, *e;
    bool bad = false;
    bool eat(char c) {
        while (p < e && static_cast<unsigned char>(*p) <= ' ') ++p;
        return p < e && *p == c ? ++p, true : false;
    }
    [[nodiscard]] bool next_is(char c) {
        const bool is = eat(c);
        if (is) --p;
        return is;
    }
    std::string text() {
        std::string o;
        if (!eat('"')) return bad = true, o;
        while (p < e && *p != '"') {
            if (*p == '\\' && p + 1 < e) ++p;
            o += *p++;
        }
        p < e ? void(++p) : void(bad = true);
        return o;
    }
    double number() { // ("null" is 0)
        (void)eat('\0');
        char* q = nullptr;
        const double v = std::strtod(p, &q);
        if (q == p) return skip(), 0;
        p = q;
        return v;
    }
    template <class F> void object(F&& f) {
        if (!eat('{')) return void(bad = true);
        if (eat('}')) return;
        while (!bad) {
            const auto k = text();
            if (!eat(':')) return void(bad = true);
            f(k);
            if (eat(',')) continue;
            if (!eat('}')) bad = true;
            return;
        }
    }
    template <class F> void array(F&& f) {
        if (!eat('[')) return void(bad = true);
        if (eat(']')) return;
        while (!bad) {
            f();
            if (eat(',')) continue;
            if (!eat(']')) bad = true;
            return;
        }
    }
    void skip() {
        while (p < e && static_cast<unsigned char>(*p) <= ' ') ++p;
        if (p >= e) return void(bad = true);
        if (*p == '"') return void(text());
        if (*p == '{') return object([&](const std::string&) { skip(); });
        if (*p == '[') return array([&] { skip(); });
        while (p < e && *p != ',' && *p != '}' && *p != ']') ++p;
    }
};

} // namespace omsi::routegen

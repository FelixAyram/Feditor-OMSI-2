#pragma once
// The little JSON that the screens (Java) get
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace feditor {
class Json {
public:
    Json& obj(const char* k = nullptr) { return open(k, '{'); }
    Json& arr(const char* k = nullptr) { return open(k, '['); }
    Json& end(char c = '}') {
        s_ += c;
        first_ = false;
        return *this;
    }
    Json& put(const char* k, std::string_view v) { return key(k), text(v); }
    Json& put(const char* k, const char* v) { return put(k, std::string_view(v)); }
    Json& put(const char* k, const std::string& v) { return put(k, std::string_view(v)); }
    Json& put(const char* k, bool v) { return key(k), s_ += v ? "true" : "false", *this; }
    template <class T>
        requires std::is_integral_v<T>
    Json& put(const char* k, T v) {
        return key(k), s_ += std::to_string(v), *this;
    }
    Json& put(const char* k, double v) {
        char b[40];
        std::snprintf(b, sizeof b, "%.10g", std::isfinite(v) ? v : 0.0);
        for (char& c : b)
            if (c == ',') c = '.';
        return key(k), s_ += b, *this;
    }
    const std::string& str() const { return s_; }

private:
    void key(const char* k) {
        if (!first_) s_ += ',';
        first_ = false;
        if (k) text(k), s_ += ':';
    }
    Json& open(const char* k, char c) {
        key(k);
        s_ += c;
        first_ = true;
        return *this;
    }
    Json& text(std::string_view v);
    std::string s_;
    bool first_ = true;
};
} // namespace feditor

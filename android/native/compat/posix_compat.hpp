#pragma once
// Force-included (-include) in every Feditor source built for Android (and for its tests on Linux): the few names of the
// Microsoft C library that the portable parts use. The PC build never sees this file.
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwctype>
#include <strings.h>

inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int _strnicmp(const char* a, const char* b, std::size_t n) { return strncasecmp(a, b, n); }
inline int _wcsicmp(const wchar_t* a, const wchar_t* b) {
    for (;; ++a, ++b) {
        const wint_t x = std::towlower(static_cast<wint_t>(*a)), y = std::towlower(static_cast<wint_t>(*b));
        if (x != y) return x < y ? -1 : 1;
        if (!x) return 0;
    }
}
// paths are UTF-8 char strings here: c_str() of a path gives char
inline int _wcsicmp(const char* a, const wchar_t* b) {
    for (;; ++a, ++b) {
        const wint_t x = std::towlower(static_cast<wint_t>(static_cast<unsigned char>(*a)));
        const wint_t y = std::towlower(static_cast<wint_t>(*b));
        if (x != y) return x < y ? -1 : 1;
        if (!x) return 0;
    }
}
inline int _wcsnicmp(const char* a, const char* b, std::size_t n) { return strncasecmp(a, b, n); }
inline int localtime_s(std::tm* out, const std::time_t* t) { return localtime_r(t, out) ? 0 : 1; }
inline int gmtime_s(std::tm* out, const std::time_t* t) { return gmtime_r(t, out) ? 0 : 1; }

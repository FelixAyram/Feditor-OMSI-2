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

#if defined(__ANDROID__) && !defined(__LP64__) && __ANDROID_API__ < 24 // (32 bits before Android 7: files up to 2 GB)
inline int fseeko(FILE* f, off_t at, int from) { return std::fseek(f, static_cast<long>(at), from); }
inline off_t ftello(FILE* f) { return std::ftell(f); }
#endif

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
inline const wchar_t* _wgetenv(const wchar_t*) { return nullptr; }
int _wfopen_s(FILE** f, const char* name, const wchar_t* how); // gen/win.cpp

// The NDK's C++ library reads no fractions with from_chars yet (libc++ 20 does)
#if defined(__cplusplus) && defined(__ANDROID__)
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <string>
#include <version>
#if defined(_LIBCPP_VERSION) && _LIBCPP_VERSION < 200000
namespace std {
inline from_chars_result from_chars(const char* a, const char* b, double& out) {
    string s; // (strtod takes more than from_chars does: blanks, a plus sign, hexadecimal)
    for (const char* p = a; p < b && s.size() < 64 && ((*p >= '0' && *p <= '9') || *p == '.' || *p == '-' || *p == '+' || *p == 'e' || *p == 'E'); ++p) s += *p;
    char* end = nullptr;
    const double v = s.empty() || s[0] == '+' ? 0 : strtod(s.c_str(), &end);
    if (!end || end == s.c_str()) return {a, errc::invalid_argument};
    return out = v, from_chars_result{a + (end - s.c_str()), errc{}};
}
inline from_chars_result from_chars(const char* a, const char* b, float& out) {
    double d = 0;
    const auto r = from_chars(a, b, d);
    if (r.ec == errc{}) out = static_cast<float>(d);
    return r;
}
#ifdef __SIZEOF_INT128__
inline string to_string(__int128 v) { return to_string(static_cast<long long>(v)); } // (the time of a file counts in those)
#endif
namespace chrono {
template <class To, class From, class D> time_point<To, D> clock_cast(const time_point<From, D>& t) { return time_point<To, D>(t.time_since_epoch()); } // (both count from 1970)
} // namespace chrono
} // namespace std
#endif
#endif

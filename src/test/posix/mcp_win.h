#pragma once
// A little more of Windows, for src/net/mcp_server.cpp in mcp_server_test (given with -include).
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <unistd.h>
#include <winsock2.h>
inline int accept(int s, std::nullptr_t, std::nullptr_t) { return ::accept(s, static_cast<sockaddr*>(nullptr), static_cast<socklen_t*>(nullptr)); }
using BYTE = unsigned char;
using HANDLE = void*;
using u_short = unsigned short;
#define SD_SEND SHUT_WR
#define SO_EXCLUSIVEADDRUSE SO_REUSEADDR
#define WM_NULL 0
#define INVALID_HANDLE_VALUE reinterpret_cast<HANDLE>(-1)
#define STD_INPUT_HANDLE 0
#define STD_OUTPUT_HANDLE 1
#define CRYPTPROTECT_UI_FORBIDDEN 0
#define MOVEFILE_REPLACE_EXISTING 0
inline void Sleep(unsigned ms) { usleep(ms * 1000); }
inline DWORD GetCurrentThreadId() { return 1; }
inline void PostThreadMessageW(DWORD, int, int, int) {}
inline HANDLE GetStdHandle(int n) { return reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(n + 1)); }
inline bool ReadFile(HANDLE h, void* b, DWORD n, DWORD* got, void*) { const auto r = ::read(static_cast<int>(reinterpret_cast<std::intptr_t>(h)) - 1, b, n); return *got = r > 0 ? static_cast<DWORD>(r) : 0, r >= 0; }
inline bool WriteFile(HANDLE h, const void* b, DWORD n, DWORD* put, void*) { const auto r = ::write(static_cast<int>(reinterpret_cast<std::intptr_t>(h)) - 1, b, n); return *put = r > 0 ? static_cast<DWORD>(r) : 0, r >= 0; }
inline void ExitProcess(int n) { ::_exit(n); }
struct DATA_BLOB {
    DWORD cbData;
    BYTE* pbData;
};
inline bool same_blob(DATA_BLOB* i, DATA_BLOB* o) { return o->pbData = static_cast<BYTE*>(std::malloc(i->cbData)), std::memcpy(o->pbData, i->pbData, o->cbData = i->cbData), true; }
#define CryptProtectData(i, a, b, c, d, e, o) same_blob(i, o)
#define CryptUnprotectData(i, a, b, c, d, e, o) same_blob(i, o)
#define LocalFree std::free
#define SecureZeroMemory(p, n) std::memset(p, 0, n)
inline bool MoveFileExW(const char* a, const char* b, int) { return std::rename(a, b) == 0; }
// (there, closing a socket wakes who waits on it)
#define closesocket(s) (::shutdown(s, SHUT_RDWR), ::close(s))

#pragma once
// Just enough of Windows for src/net/coop_session.cpp to run on Linux in coop_loop_test: its sockets are these. Nothing of
// the editor uses this folder.
#include <arpa/inet.h>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

using SOCKET = int;
constexpr int INVALID_SOCKET = -1, SOCKET_ERROR = -1, WSAEWOULDBLOCK = EAGAIN;
using BOOL = int;
using DWORD = unsigned long;
using HRESULT = long;
using UINT = unsigned;
using ULONGLONG = unsigned long long;
using PWSTR = wchar_t*;
#define TRUE 1
#define FALSE 0
struct WSADATA {};
#define MAKEWORD(a, b) 0
inline int WSAStartup(int, WSADATA*) { return 0; }
inline void WSACleanup() {}
inline int WSAGetLastError() { return errno == EINPROGRESS ? EAGAIN : errno; }
inline int closesocket(int s) { return ::close(s); }
inline int ioctlsocket(int s, unsigned long, unsigned long*) { return fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK); }
// (Windows: int lengths, the first number of select is not looked at)
#define select(n, ...) ::select(FD_SETSIZE, __VA_ARGS__)
inline int accept(int s, sockaddr* a, int* n) { socklen_t l = static_cast<socklen_t>(*n); return ::accept(s, a, &l); }
inline long recvfrom(int s, char* b, size_t n, int f, sockaddr* a, int* k) { socklen_t l = static_cast<socklen_t>(*k); return ::recvfrom(s, b, n, f, a, &l); }
inline int getsockopt(int s, int l, int o, char* v, int* n) { socklen_t k = static_cast<socklen_t>(*n); return ::getsockopt(s, l, o, v, &k); }
struct tcp_keepalive {
    unsigned long onoff, keepalivetime, keepaliveinterval;
};
#define SIO_KEEPALIVE_VALS 0
inline int WSAIoctl(int, int, void*, size_t, void*, int, DWORD*, void*, void*) { return 0; }
inline ULONGLONG GetTickCount64() { timespec t{}; clock_gettime(CLOCK_MONOTONIC, &t); return static_cast<ULONGLONG>(t.tv_sec) * 1000ull + static_cast<ULONGLONG>(t.tv_nsec) / 1000000ull; }
inline int localtime_s(std::tm* o, const std::time_t* t) { return localtime_r(t, o) ? 0 : 1; }
// no router, no folders of Windows
#define SUCCEEDED(x) ((x) >= 0)
#define COINIT_MULTITHREADED 0
#define CLSCTX_ALL 0
#define VARIANT_TRUE -1
#define FOLDERID_RoamingAppData 0
inline HRESULT SHGetKnownFolderPath(int, int, void*, PWSTR*) { return -1; }
inline void CoTaskMemFree(void*) {}
inline HRESULT CoInitializeEx(void*, int) { return -1; }
inline void CoUninitialize() {}
using BSTR = wchar_t*;
inline BSTR SysAllocString(const wchar_t*) { return nullptr; }
inline void SysFreeString(BSTR) {}
struct IStaticPortMapping {
    HRESULT get_ExternalIPAddress(BSTR*) { return -1; }
    void Release() {}
};
struct IStaticPortMappingCollection {
    HRESULT Remove(long, BSTR) { return -1; }
    HRESULT Add(long, BSTR, long, BSTR, int, BSTR, IStaticPortMapping**) { return -1; }
    void Release() {}
};
struct IUPnPNAT {
    HRESULT get_StaticPortMappingCollection(IStaticPortMappingCollection**) { return -1; }
    void Release() {}
};
struct UPnPNAT {};
#define __uuidof(x) 0
inline HRESULT CoCreateInstance(int, void*, int, int, void**) { return -1; }

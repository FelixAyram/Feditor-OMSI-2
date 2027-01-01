#include "omsi/http_client.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <vector>

#pragma comment(lib, "winhttp.lib")

namespace omsi::http {
namespace {

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

bool crack_url(const std::wstring& url, std::wstring& host, std::wstring& path, INTERNET_PORT& port,
               bool& secure) {
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    // Heap only. Leave ExtraInfo NULL so ?query stays inside UrlPath (separate ExtraInfo
    // left dw*Length stale → std::string::append "string too long" on DEM batches).
    std::vector<wchar_t> host_buf(256);
    std::vector<wchar_t> path_buf((std::max)(url.size() + 64u, static_cast<std::size_t>(4096)));
    uc.lpszHostName = host_buf.data();
    uc.dwHostNameLength = static_cast<DWORD>(host_buf.size());
    uc.lpszUrlPath = path_buf.data();
    uc.dwUrlPathLength = static_cast<DWORD>(path_buf.size());
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) return false;
    if (uc.dwHostNameLength >= host_buf.size() || uc.dwUrlPathLength >= path_buf.size()) return false;
    host.assign(host_buf.data(), uc.dwHostNameLength);
    path.assign(path_buf.data(), uc.dwUrlPathLength);
    port = uc.nPort;
    secure = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    return true;
}

HINTERNET shared_session(bool slow) {
    // slow: large files (DEM ranges of ~14 MiB, GTFS .zip) need a longer receive window and arrive as they are
    static std::mutex mx;
    static HINTERNET ses[2]{};
    std::lock_guard lk(mx);
    HINTERNET& s = ses[slow ? 1 : 0];
    if (s) return s;
    s = WinHttpOpen(L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) omsi-f4-engine/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) return nullptr;
    WinHttpSetTimeouts(s, 8000, 8000, slow ? 60000 : 15000, slow ? 180000 : 30000);
    // S3 / modern APIs need TLS 1.2+ (WinHTTP default can omit it on older stacks).
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
    protocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
    WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
#ifdef WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL
    DWORD h2 = WINHTTP_PROTOCOL_FLAG_HTTP2;
    WinHttpSetOption(s, WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL, &h2, sizeof(h2));
#endif
    if (!slow) {
        DWORD zip = WINHTTP_DECOMPRESSION_FLAG_GZIP | WINHTTP_DECOMPRESSION_FLAG_DEFLATE;
        WinHttpSetOption(s, WINHTTP_OPTION_DECOMPRESSION, &zip, sizeof(zip));
    }
    return s;
}

// How fast it comes down: the bytes over the time something was on its way, a minute of it at most (older ones fade)
struct NetMeter {
    std::mutex mu;
    std::chrono::steady_clock::time_point counted; // (up to here: what overlaps is one stretch)
    double bytes = 0, seconds = 0;
};
NetMeter& net_meter() {
    static NetMeter m;
    return m;
}
struct Metered {
    std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
    std::uint64_t bytes = 0;
    void answered() { // (a server that thinks for seconds says nothing of the line)
        const auto now = std::chrono::steady_clock::now();
        if (now - from > std::chrono::seconds(2)) from = now;
    }
    Metered() = default;
    ~Metered() {
        if (!bytes) return;
        auto& m = net_meter();
        std::lock_guard lk(m.mu);
        const auto now = std::chrono::steady_clock::now();
        const auto start = from > m.counted ? from : m.counted;
        m.bytes += static_cast<double>(bytes);
        m.seconds += std::chrono::duration<double>(now - start).count();
        m.counted = now;
        if (m.seconds > 60) m.bytes *= 30 / m.seconds, m.seconds = 30;
    }
    Metered(const Metered&) = delete;
    Metered& operator=(const Metered&) = delete;
};

HttpResponse request(const std::wstring& method, const std::wstring& url, const std::string* json_body,
                     const std::wstring* extra_headers = nullptr, std::ofstream* to_file = nullptr,
                     const std::function<bool(std::uint64_t, std::uint64_t)>* progress = nullptr) {
    HttpResponse out{};
    std::wstring host, path;
    INTERNET_PORT port = 0;
    bool secure = true;
    if (!crack_url(url, host, path, port, secure)) {
        out.error = "invalid url";
        return out;
    }

    // One session for the whole program: its connections stay open, so the hundreds of small pictures of a map do not
    // greet the server (DNS, TCP, TLS) one by one, and big answers come compressed.
    const bool dem_range = extra_headers && extra_headers->find(L"Range:") != std::wstring::npos;
    HINTERNET session = shared_session(dem_range || to_file);
    if (!session) {
        out.error = "WinHttpOpen failed";
        return out;
    }

    HINTERNET connect = WinHttpConnect(session, host.c_str(), port, 0);
    if (!connect) {
        out.error = "WinHttpConnect failed";
        return out;
    }

    DWORD flags = secure ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET req = WinHttpOpenRequest(connect, method.c_str(), path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!req) {
        WinHttpCloseHandle(connect);
        out.error = "WinHttpOpenRequest failed";
        return out;
    }

    std::wstring hdr_owned;
    LPCWSTR headers = WINHTTP_NO_ADDITIONAL_HEADERS;
    DWORD hdr_len = 0;
    if (json_body) {
        // (a Content-Type of the caller's own replaces the default one)
        if (!extra_headers || extra_headers->find(L"Content-Type:") == std::wstring::npos)
            hdr_owned = L"Content-Type: application/json\r\n";
        if (extra_headers && !extra_headers->empty()) hdr_owned += *extra_headers;
        headers = hdr_owned.c_str();
        hdr_len = static_cast<DWORD>(-1);
    } else if (extra_headers && !extra_headers->empty()) {
        headers = extra_headers->c_str();
        hdr_len = static_cast<DWORD>(-1);
    }

    const void* body_ptr = json_body ? json_body->data() : WINHTTP_NO_REQUEST_DATA;
    const DWORD body_len = json_body ? static_cast<DWORD>(json_body->size()) : 0;

    Metered meter;
    if (!WinHttpSendRequest(req, headers, hdr_len, const_cast<void*>(body_ptr), body_len, body_len, 0)) {
        WinHttpCloseHandle(req);
        WinHttpCloseHandle(connect);
        out.error = "WinHttpSendRequest failed";
        return out;
    }
    if (!WinHttpReceiveResponse(req, nullptr)) {
        WinHttpCloseHandle(req);
        WinHttpCloseHandle(connect);
        out.error = "WinHttpReceiveResponse failed";
        return out;
    }

    meter.answered();

    DWORD status = 0;
    DWORD status_size = sizeof(status);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &status_size, WINHTTP_NO_HEADER_INDEX);
    out.status = static_cast<int>(status);

    { // Retry-After: seconds, or a date
        wchar_t ra[128]{};
        DWORD ra_sz = sizeof(ra);
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_RETRY_AFTER, WINHTTP_HEADER_NAME_BY_INDEX, ra, &ra_sz, WINHTTP_NO_HEADER_INDEX)) {
            constexpr long long kDay = 24 * 3600;
            long long secs = 0;
            SYSTEMTIME at{};
            FILETIME then{}, now{};
            if (ra[0] >= L'0' && ra[0] <= L'9') secs = _wcstoi64(ra, nullptr, 10);
            else if (WinHttpTimeToSystemTime(ra, &at) && SystemTimeToFileTime(&at, &then)) {
                GetSystemTimeAsFileTime(&now);
                const auto ticks = [](const FILETIME& f) { return static_cast<long long>((static_cast<unsigned long long>(f.dwHighDateTime) << 32) | f.dwLowDateTime); };
                secs = (ticks(then) - ticks(now)) / 10000000;
            }
            out.retry_after = static_cast<int>(secs < 0 ? 0 : secs > kDay ? kDay : secs);
        }
    }

    // Content-Length / Content-Range total (for ZIP EOCD / surgical extracts).
    {
        wchar_t cr[128]{};
        DWORD cr_sz = sizeof(cr);
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_RANGE, WINHTTP_HEADER_NAME_BY_INDEX, cr, &cr_sz,
                                WINHTTP_NO_HEADER_INDEX)) {
            // bytes 0-0/864903137
            const wchar_t* slash = nullptr;
            for (wchar_t* p = cr; *p; ++p)
                if (*p == L'/') slash = p;
            if (slash && slash[1]) out.content_length = _wcstoui64(slash + 1, nullptr, 10);
        }
        if (out.content_length == 0) {
            DWORD cl = 0;
            DWORD cl_sz = sizeof(cl);
            if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &cl, &cl_sz, WINHTTP_NO_HEADER_INDEX))
                out.content_length = cl;
        }
    }

    // Cap body for Range probes / runaway servers (48 MiB — FABDEM 1° store member ~14 MiB).
    constexpr std::size_t kMaxBody = 48u * 1024u * 1024u;
    std::uint64_t filed = 0;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req, &avail)) {
            if (to_file) out.error = "connection lost";
            break;
        }
        if (avail == 0) break;
        if (to_file) { // straight to disk
            out.body.resize(avail);
            DWORD got = 0;
            if (!WinHttpReadData(req, out.body.data(), avail, &got)) {
                out.error = "connection lost";
                break;
            }
            if (got == 0) break;
            to_file->write(reinterpret_cast<const char*>(out.body.data()), got);
            filed += got;
            meter.bytes += got;
            if (progress && !(*progress)(filed, out.content_length)) {
                out.error = "cancelled";
                break;
            }
            continue;
        }
        if (out.body.size() >= kMaxBody) break;
        if (out.body.size() + avail > kMaxBody) avail = static_cast<DWORD>(kMaxBody - out.body.size());
        const std::size_t off = out.body.size();
        out.body.resize(off + avail);
        DWORD read = 0;
        if (!WinHttpReadData(req, out.body.data() + off, avail, &read)) break;
        out.body.resize(off + read);
        meter.bytes += read;
        if (read == 0) break;
    }

    WinHttpCloseHandle(req);
    WinHttpCloseHandle(connect);
    return out;
}

} // namespace

double net_speed() {
    auto& m = net_meter();
    std::lock_guard lk(m.mu);
    return m.bytes >= 1024.0 * 1024.0 && m.seconds > 0.3 ? m.bytes / m.seconds : 0.0;
}

HttpResponse http_get(const std::wstring& url) { return request(L"GET", url, nullptr, nullptr); }

HttpResponse http_get_file(const std::wstring& url, const std::filesystem::path& file,
                           const std::function<bool(std::uint64_t, std::uint64_t)>& progress) {
    auto part = file;
    part += L".part";
    HttpResponse r;
    {
        std::ofstream f(part, std::ios::binary | std::ios::trunc);
        r = request(L"GET", url, nullptr, nullptr, &f, progress ? &progress : nullptr);
        if (!f && r.error.empty()) r.error = "write failed";
    }
    r.body.clear();
    std::error_code ec;
    if (r.status == 200 && r.error.empty()) std::filesystem::rename(part, file, ec);
    else std::filesystem::remove(part, ec);
    if (ec && r.error.empty()) r.error = ec.message();
    return r;
}

HttpResponse http_get(const std::wstring& url, const std::wstring& extra_headers) {
    return request(L"GET", url, nullptr, &extra_headers);
}

HttpResponse http_post_json(const std::wstring& url, const std::string& json_body) {
    return request(L"POST", url, &json_body, nullptr);
}

HttpResponse http_post(const std::wstring& url, const std::string& body, const std::wstring& extra_headers) {
    return request(L"POST", url, &body, &extra_headers);
}

} // namespace omsi::http

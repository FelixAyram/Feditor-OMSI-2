#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace omsi::http {

struct HttpResponse {
    int status = 0;
    std::vector<std::uint8_t> body;
    std::string error;
    // From Content-Length or Content-Range total (bytes A-B/TOTAL). 0 if unknown.
    std::uint64_t content_length = 0;
    // Seconds the server asks to be left alone (Retry-After, a number or a date). 0 if it does not say.
    int retry_after = 0;
};

// Bytes a second of what came down lately, all the downloads at once (0: too little to tell).
[[nodiscard]] double net_speed();

[[nodiscard]] HttpResponse http_get(const std::wstring& url);
// Optional extra request headers (e.g. L"Range: bytes=0-1023\r\n").
[[nodiscard]] HttpResponse http_get(const std::wstring& url, const std::wstring& extra_headers);
// `size` bytes of it from `from`, in pieces over several connections at once. Empty: it could not be had, or stop() said so.
[[nodiscard]] std::vector<std::uint8_t> http_get_part(const std::wstring& url, std::uint64_t from, std::uint64_t size,
                                                      const std::function<bool()>& stop = {});
// Straight to a file (any size), a large one in pieces over several connections where the server gives them. progress(received, total or 0) returns false to stop.
[[nodiscard]] HttpResponse http_get_file(const std::wstring& url, const std::filesystem::path& file,
                                         const std::function<bool(std::uint64_t, std::uint64_t)>& progress = {});
[[nodiscard]] HttpResponse http_post_json(const std::wstring& url, const std::string& json_body);
// POST with headers of the caller's own (a "Content-Type: ...\r\n" there replaces application/json).
[[nodiscard]] HttpResponse http_post(const std::wstring& url, const std::string& body, const std::wstring& extra_headers);

} // namespace omsi::http

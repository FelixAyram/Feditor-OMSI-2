#pragma once
// New maps from a real line or a place: the PC's generator (src/routegen), built for the phone. What it asks of Windows is
// in compat/win and win.cpp; its downloads are in http.cpp.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace feditor::gen {
// The folder that holds "assets" (the generator looks for it beside the program)
void set_home(const std::filesystem::path& folder);
std::filesystem::path home();
// "AR" -> "Argentina" in the phone's language; "" -> the code of the country the phone is in
extern std::function<std::string(const std::string&)> country;

// OMSI's own template of a new map, if the chosen folder does not bring it: an empty one of ours
void need_template(const std::filesystem::path& omsi);

// What the screens ask (gen.cpp): a command and its answer in JSON. The searches wait for the net: on a thread of their own.
std::string cmd(const std::string& name, const std::string& arg, const std::filesystem::path& omsi);

// One request: every piece of the answer goes to `take` (false: enough), after `began` with the status and the headers.
struct Request {
    std::string method = "GET", url, headers; // headers: "Name: value\r\n" each
    const std::string* body = nullptr;
    std::function<void(int status, const std::string& headers)> began;
    std::function<bool(const char* data, std::size_t n)> take;
};
// "" or what went wrong. On Android through Java (jni.cpp); on a PC, for the checks, with the curl program.
std::string fetch(const Request& r);
} // namespace feditor::gen

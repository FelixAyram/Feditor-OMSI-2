#pragma once
// Feditor as a server of the Model Context Protocol: an AI of the person's own (Claude, an editor, a local model with a
// client) asks for the tools there are and uses them. Off until it is turned on in "Asistente".
//   mcp_protocol.cpp  the messages, without network nor map: revision 2026-07-28 and, for the programs of before, the ones
//                     with "initialize" (2025-11-25, 2025-06-18, 2025-03-26).
//   mcp_server.cpp    the local address (only 127.0.0.1, with a key) and "Feditor.exe --mcp", which a program starts and talks
//                     to by its standard input and output.
//   What each tool does to the map is in app/detail/modules/mod_assistant_mcp.inc.cpp: it runs in the editor's own thread.
//   An AI that is not on this PC comes by ai_link.hpp, with fewer tools.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "beamng/bng_json.hpp"

namespace omsi::mcp {

using Json = bng::JsonValue;

struct Answer { // of a tool
    bool ok = true;
    std::string text; // for the AI to read
    std::string jpeg; // a picture, in base64 ("": none)
    // it is not done yet: to be asked again in a while with this ticket; how far it is, of how much (0: not known), and what
    // it is doing. Meanwhile the editor answers others.
    bool again = false;
    std::string ticket{}, said{};
    double done = 0, total = 0;
};
// Of a call that takes long: whom to tell how it goes, and whether whoever asked has had enough
struct Flow {
    std::function<void(double done, double total, const std::string& said)> tell;
    std::function<bool()> stopped;
};
using Call = std::function<Answer(const std::string& tool, const Json& arguments)>;
using LongCall = std::function<Answer(const std::string& tool, const Json& arguments, const Flow& flow)>;

struct Headers { // of an HTTP request, what the protocol looks at
    std::string version, method, name;
};
struct Reply {
    int status = 200;
    std::string body; // "" : none
};
// One message. http: null when it came by standard input.
[[nodiscard]] Reply handle(std::string_view message, const Headers* http, const Call& call);
// The same for who can be told something before the answer. send: a whole message (notifications/progress), given only when
// the request brought a progressToken. Stopped halfway, the answer is none at all (status 499, no body).
struct Line {
    std::function<void(const std::string& message)> send;
    std::function<bool()> stopped;
};
[[nodiscard]] Reply handle(std::string_view message, const Headers* http, const LongCall& call, const Line& line);
[[nodiscard]] std::string id_of(std::string_view message);     // of a request, as JSON ("": it is none)
[[nodiscard]] std::string cancelled(std::string_view message); // the id a notifications/cancelled is about ("": it is none)
[[nodiscard]] std::string header_text(std::string_view value); // "=?base64?...?=" as what it says; "" if it is badly written
class Calls { // those under way, to cancel one by its id
public:
    std::shared_ptr<std::atomic<bool>> open(const std::string& id);
    void shut(const std::string& id, const std::shared_ptr<std::atomic<bool>>& c);
    bool cancel(const std::string& id); // (only if there is one and no more with it: two programs may count alike)

private:
    std::mutex mu_;
    std::vector<std::pair<std::string, std::shared_ptr<std::atomic<bool>>>> v_;
};
// Asks again until it is done, telling how it goes; stopped: asks once more with stop, and that is that.
[[nodiscard]] Answer turns(const std::function<Answer(int turn, const std::string& ticket, bool stop)>& ask, const Flow& flow, std::chrono::milliseconds pause);
class Events { // what comes in a text/event-stream, by pieces
public:
    void feed(std::string_view bytes) { in_.append(bytes); }
    bool next(std::string& data);

private:
    std::string in_;
};
[[nodiscard]] const Json& tools();                                    // as they are listed
[[nodiscard]] std::string check(const std::string& tool, const Json& a); // what is wrong with those arguments ("": nothing)
[[nodiscard]] std::string clean_utf8(std::string s);                  // whatever is not UTF-8 becomes "?"
[[nodiscard]] std::string base64(std::string_view bytes);

// ---- what is remembered (beside the program, in feditor_ia.txt; the keys only for this Windows user) ----
struct Settings {
    bool on = false;    // others may connect
    bool alone = false; // and change the map without asking each time
    int port = 0;       // where it listens (0: not yet)
    std::string key;    // what they have to say
    bool model = false; // a model of one's own for what the assistant does not understand
    std::string model_url = "http://localhost:11434/v1", model_name, model_key;
};
[[nodiscard]] Settings load_settings();
bool save_settings(const Settings& s);
[[nodiscard]] std::string new_key();

// ---- the server ----
struct Job { // a tool asked for, until the editor's thread has done it
    std::string tool;
    Json args;
    int step = 0; // the editor's own
    int turn = 0;       // asked again so many times (Answer::again)
    std::string ticket;
    bool stop = false;  // whoever asked has had enough: stop what that ticket is about
    std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now();
    std::mutex mu;
    std::condition_variable cv;
    std::optional<Answer> answer;
    std::atomic<bool> left{false}; // nobody waits for it any more
    bool linked = false;           // it came from the internet, by ai_link.hpp: it has its own say about asking
};
bool start(Settings& s, std::string& error); // s.port: the one it got
void expect(std::chrono::seconds s); // a map is about to be opened: whoever asks meanwhile waits for it, up to that
void attend(bool on); // is there a map open to work on? (off: whoever asks, and whoever waits, is told so)
void stop();
[[nodiscard]] bool running();
// For ai_link.hpp: the way to the editor as it is now (none if it is not running). What takes long is answered before a
// minute has gone by, as it is then: the lines of the internet do not wait for more.
[[nodiscard]] LongCall linked_line();
[[nodiscard]] std::shared_ptr<Job> next_job(); // null: none
void finish(const std::shared_ptr<Job>& j, Answer a);
// Is something being asked for, or was a moment ago? The editor does not go to sleep behind other windows then.
[[nodiscard]] bool busy();
[[nodiscard]] double last_use(); // seconds since the last request (< 0: none yet)

// "Feditor.exe --mcp": standard input and output on one side, the open editor on the other.
int bridge();

} // namespace omsi::mcp

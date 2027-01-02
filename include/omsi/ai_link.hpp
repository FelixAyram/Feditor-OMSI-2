#pragma once
// An AI that is not on this PC (ChatGPT, Gemini, Grok, Claude... in the browser or the phone) works on the open map.
//   By a link: a private HTTPS address that speaks MCP. Feditor calls out, nothing is opened in the router. Two ways, the
//     same for the AI: Cloudflare's free quick tunnel (coop_tunnel.hpp), or a meeting point of one's own (relay/).
//   By copying and pasting, for the AIs that take no link: a text with what there is to work with, and the plan they answer
//     with, which is read, shown and done here.
//   Nothing of it is on by itself or goes on once Feditor is closed: the link (256 bits), what it may do and its end are of this
//   session. What deletes, saves, opens other maps or writes files is closed until the person opens it, one by one. What
//   arrives is only ever a tool with its arguments, or nothing. Changes go by "Aplicar" and Ctrl+Z like any other.
#include <string>
#include <vector>

#include "omsi/mcp.hpp"

namespace omsi::ai_link {

// ---- what it may do, until Feditor is closed ----
struct Tool {
    const char* name;
    bool open;   // from the start
    bool picture; // it answers with one: of no use when pasting
};
[[nodiscard]] const std::vector<Tool>& tools(); // (one that is not here is never for the link)
[[nodiscard]] const char* label(const std::string& tool); // in the person's language
[[nodiscard]] bool allowed(const std::string& tool);
void allow(const std::string& tool, bool yes);
[[nodiscard]] bool alone(); // it changes the map without asking each time
void let_alone(bool yes);

// ---- the link ----
enum class Is { off, opening, on, failed };
struct State {
    Is is = Is::off;
    std::string link, status;  // status: for the person to read
    std::string who, tool;     // who says to be connected, and the last it used
    int asked = 0;             // so many requests
    double since = -1.0;       // seconds since the last one (< 0: none)
    int minutes = 0;           // it has left
    bool moved = false;        // the tunnel died and the new one has another address: the link has to be pasted again
};
[[nodiscard]] State state();
void start(mcp::LongCall line, int hours);
void copied(); // the person has the new address
void stop(); // the link is dead from this moment; the next one is another
[[nodiscard]] std::string relay(); // the meeting point of one's own ("": the tunnel), remembered in feditor_enlace.txt
bool set_relay(std::string address); // false: it is no https:// address

// ---- copying and pasting ----
struct Step {
    std::string tool;
    mcp::Json args;
    std::string result;
    int is = 0; // 0 to do, 1 in hand, 2 done, -1 it went wrong
};
struct Plan {
    std::vector<Step> steps;
    bool running = false;
    std::string problem; // what is wrong with what was pasted
};
[[nodiscard]] Plan plan();
void write_prompt(mcp::LongCall line);      // on its own thread; then take_text() has it
void read_plan(const std::string& pasted);  // it is only read: run_plan does it
void run_plan(mcp::LongCall line);
void drop_plan();
[[nodiscard]] std::string results();        // of the plan, to paste back to the AI
bool take_text(std::string& text);          // for the clipboard, which is the window's thread's business

[[nodiscard]] bool busy(); // any of the above needs the way to the editor

} // namespace omsi::ai_link

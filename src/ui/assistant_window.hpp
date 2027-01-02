#pragma once
// The "Asistente" window: one line to write in, what it would change in plain words, Aplicar and Cancelar; below, letting an
// AI of the person's own connect, and a model of their own. What a request means is map_assistant.hpp's; what it changes,
// app/detail/modules/mod_assistant.inc.cpp's; the connections, mcp.hpp's and assistant_model.hpp's.
#include <functional>
#include <string>
#include <vector>

#include "omsi/mcp.hpp"

namespace omsi::ui {

struct AssistantView {
    bool* open = nullptr;
    const std::vector<std::string>* lines = nullptr; // what waits for Aplicar (empty: nothing)
    const std::string* note = nullptr;               // what it has to say
    bool examples = false;                           // with things to ask for
    bool foreign = false;                            // it is the connected AI who asks for those lines
    bool thinking = false;                           // a model is being asked
    float done = -1.f;                               // 0..1 while the things are being put
    std::function<void(const std::string&)> ask;
    std::function<void()> apply, cancel;
    // the connections
    mcp::Settings* ai = nullptr;
    const std::string* ai_problem = nullptr;
    const std::string* exe = nullptr; // this program's file
    std::string sent;                 // what a model is told of the map
    std::function<void(bool connection)> ai_changed;
    std::function<void()> new_key;
    std::function<mcp::LongCall()> line; // to the editor, for the link and the pasted plans (ai_link_panel.hpp)
};
void draw_assistant_window(const AssistantView& v);

} // namespace omsi::ui

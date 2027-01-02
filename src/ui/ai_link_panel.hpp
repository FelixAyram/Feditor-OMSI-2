#pragma once
// Two sections of the "Asistente" window: the link for an AI on the internet, and its plans by copying and pasting; and the
// notice that is always in sight while the link is open. What they do is omsi/ai_link.hpp's.
#include <functional>

#include "omsi/mcp.hpp"

namespace omsi::ui {

using LineToEditor = std::function<mcp::LongCall()>; // none if it could not be had
void draw_ai_link(const LineToEditor& line);
void draw_ai_paste(const LineToEditor& line);
void ai_link_frame(bool& assistant_open); // every frame

} // namespace omsi::ui

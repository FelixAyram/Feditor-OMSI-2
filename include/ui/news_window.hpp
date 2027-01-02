#pragma once
// What is new: a window of cards (once after an update, and any time from Ayuda > Novedades) and the guide that its
// "Probar" buttons start: it opens the real thing, frames the control and says what to do. Drawn by
// src/ui/detail/news_window.inc.cpp; the pictures are assets/ui/news/<card>.jpg (or .png), 640 x 360.
// The version the cards belong to is omsi::updater::kNewsVersion.

#include <cstring>

#include <imgui.h>

namespace omsi::ui {

struct GuideTarget {
    const char* wants = ""; // the control being explained, "" = none
    int scrolls = 0;        // brought into view for a few frames
    int frame = -1000;      // last seen
    bool visible = false;
    ImVec2 a, b;
};
inline GuideTarget g_guide_target;
inline bool g_support_again = false; // the window of how to support the editor, once more
inline bool g_map_thanks = false;    // the same window after a map was made, updated or extended, in its own words (once for each version)
inline int g_settings_page_request = -1; // Ajustes opens this page

// Right after a control the guide may point at.
inline void guide_mark(const char* id) {
    auto& g = g_guide_target;
    if (!*g.wants || std::strcmp(g.wants, id) != 0) return;
    if (g.scrolls < 3) {
        ++g.scrolls;
        if (ImGui::GetScrollMaxY() > 0.f) ImGui::SetScrollHereY(0.4f);
    }
    g.frame = ImGui::GetFrameCount();
    g.visible = ImGui::IsItemVisible();
    g.a = ImGui::GetItemRectMin();
    g.b = ImGui::GetItemRectMax();
}

// BeginMenu the guide may point at (open, the last item is one of the menu's own).
inline bool guided_menu(const char* label, const char* id) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool open = ImGui::BeginMenu(label);
    if (auto& g = g_guide_target; *g.wants && std::strcmp(g.wants, id) == 0) {
        g.frame = ImGui::GetFrameCount();
        g.visible = true;
        g.a = p;
        g.b = ImVec2(p.x + ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().ItemSpacing.x, p.y + ImGui::GetFrameHeight());
    }
    return open;
}

} // namespace omsi::ui

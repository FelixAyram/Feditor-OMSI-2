#pragma once

#include "ui/option_demo.hpp"

#include <functional>
#include <string>
#include <vector>

// The left panel of the streets: "what do you want to do?", in a few rows with a picture and plain words. Each opens a page
// with only what belongs to it; what needs a click on the map says so, with its measures there and then.
namespace omsi::ui::street_menu {

enum class Page : int { Home, Draw, Lanes, Cross, Add, Shape, Kind, Bridge, Bus, Count };

struct Item {
    Page page = Page::Home;
    const char* group = nullptr; // the small title over it (the first of its group brings it)
    demo::Id pic = demo::Id::None;
    const char* name = "";
    const char* text = nullptr; // what it does, on the card
    std::function<void()> run;
    bool street = true;         // it works on the street picked
    bool on = false;            // waiting for its click on the map
    bool off = false;           // not now
    std::function<void()> more; // its measures, while it waits for its click
};
struct Info {
    std::string name, about; // the street picked; empty: none
    int picked = 0;
    std::function<void()> done;  // enough of the tool that waits for a click
    std::function<void()> scope; // how far the changes go
    std::function<void()> all;   // the window with every option
};
struct State {
    Page page = Page::Home;
    char find[48] = "";
    bool open = false;   // unfolded
    bool waited = false; // a tool was waiting for its click
};

void draw(State& s, const Info& info, const std::vector<Item>& items);

} // namespace omsi::ui::street_menu

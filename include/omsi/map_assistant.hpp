#pragma once
// "Asistente": what somebody asks for in words of their own, read as one or more of a fixed set of changes to the map.
// Spanish, English, Portuguese and German; the words of the four are known at once, so a sentence may mix them. No
// network, no account: a list of words and a few rules.
//   Nothing here touches the map. An Order only says what is wanted, with its measures within their limits; how many
// things that comes to is shown before anything changes (app/detail/modules/mod_assistant.inc.cpp).
#include <string>
#include <vector>

namespace omsi::assistant {

enum class Act {
    none,
    help,
    row,       // things along a street
    one,       // one thing at the spot
    fill,      // things all over a block, or round the spot
    stop,      // a bus stop beside the street at the spot
    bump,      // a hump across the street at the spot
    one_way,   // the chosen street
    both_ways, //
    remove,    // the things of a kind there, or what is chosen
    clean,     // what stands twice on the same place
    go,        // look at a place by its name
    line,      // the generator, with that line already typed
    undo,
    count
};
enum class Thing { none, tree, lamp, house, bench, bin, chosen, count }; // chosen: the object picked in the catalogue
enum class Where { unsaid, here, street, block, selected, count };
enum class Side { unsaid, left, right, both, turns, count }; // turns: one side and then the other

struct Order {
    Act act = Act::none;
    Thing thing = Thing::none;
    Where where = Where::unsaid;
    Side side = Side::unsaid;
    float every = 0.f;  // m from one to the next (0: what is usual for it)
    float around = 0.f; // m (0: the usual)
    int many = 0;       // at the most (0: those that fit)
    bool shelter = false;
    std::string text; // the stop's name, the place, the line: as it was typed (UTF-8)
};

enum class Why {
    none,
    empty,
    unknown, // not one of the things it can do
    negated, // "don't ..."
    thing,   // put, fill or delete what?
    number,  // which line?
    place,   // where to?
    stops    // stops are not deleted by kind: the timetables name them
};
struct Reading {
    std::vector<Order> orders; // one after the other
    Why why = Why::none;       // no orders: what is missing
};

inline constexpr std::size_t kLongest = 300; // bytes of a request: the rest is not read
inline constexpr int kMost = 300;            // things one order may put or take away

[[nodiscard]] Reading read(const std::string& text);
// Measures out of bounds are brought in; false: it does not hold together (a row of nothing...). Everything that comes from
// outside goes through it.
[[nodiscard]] bool limit(Order& o);

// Small letters without accents ("Straße" -> "strasse"); other alphabets only lose their capitals.
[[nodiscard]] std::string fold(const std::string& utf8);
// How well a name on the map answers to what was asked for: 0 not at all. "estación" finds "Hauptbahnhof" too.
[[nodiscard]] int match(const std::string& wanted, const std::string& name);

[[nodiscard]] std::string brief(const Order& o); // for the log and the test: without what was typed

} // namespace omsi::assistant

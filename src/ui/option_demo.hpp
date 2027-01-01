#pragma once

#include <imgui.h>

// A small picture beside each option of the streets and the junction creator, and, with the mouse on it, a card in the
// inspector where the same picture moves: what the option does, off and then on. All drawn, no files.
namespace omsi::ui::demo {

enum class Id : int {
    None,
    // junction creator
    Simple, Full, Walks, Peds, Zebra, Raised, IslandZebra, Refuge, TurnIsland, Slip, Boulevard, Splitters, IslandKind, IslandRaised,
    IslandPainted, YellowKerb, Frames, British, StopLine, GiveWay, Arrows, LaneLines, CentreYellow, Guides, GuidesYellow, EdgeLines, ZigZag,
    EdgeYellow, Box, BikeRed, BusPaint, BusNoAcross, Grass, Trees, Lamps, LampFlip, CrossHeight, Aerial, CornerRadius, RingRadius, RingWidth,
    Flare, RingLanes, Dome, TexScale, MainRoad, HideModel, PathWidth, Handles, AddRoad, FromLight, HiddenLanes, LaneCars, Undo, Again,
    // a spline's own values and how it is laid
    Stick, Fill, Conform, SameStart, ToEnd, SameTurn, SameRadius, Adapt, StartOn3D, EndOn3D, AlignGrad, Snap, Move, Length, Turn, Radius,
    Grade, Cant, Skew, DeltaH, Mirror, GroupMirror, Complete, Split, Materials, GroundCut, Prev, Next, AlignStart, AlignEnd, Set,
    // street tools
    OneWay, WayBack, TwoWay, LaneMoreL, LaneMoreR, LaneLessL, LaneLessR, Smooth, CopyKind, PutKind, ClickKind, Straighten, EvenGrade, OnGround,
    Reverse, Join, WholeRoad, CutClick, Bay, TurnLane, MedianThrough, Zone, WalkBars, WalkRaised, WalkDots, WalkDrops, HumpLong, HumpRubber,
    Studs, Ditch, DropKerb, Mark, Sign, Rail, Hump, DeadEnd, Drive, Level, Metrobus, Station, BusLight, Stop, OsmStops, LampRow, Rise, Deck,
    Pillars, Under, DrawCurve, DrawStraight, DrawCorner, DrawTwoCorners, Parallel, ForkY, ForkR, ForkL, Blocks, Oval, Wave, Compare,
    CrossClick, CrossTouch, StickBeside, PickBeside, More,
    Count
};

void icon(Id id);                            // the picture, and the cursor left beside it for the control
void gap();                                  // the same room, empty (a control without a picture keeps the column)
void hover(Id id, const char* name, const char* text = nullptr); // for the control just drawn: under the mouse, its card shows
bool check(Id id, const char* label, bool* v, const char* text = nullptr);  // a whole row: picture, name, switch
bool button(Id id, const char* label, const ImVec2& size, const char* text = nullptr, bool lit = false);
bool combo(Id id, const char* label, int* v, const char* const* names, const Id* ids, int n, const char* text = nullptr);
bool header(Id id, const char* label, ImGuiTreeNodeFlags flags = 0);

void draw(const ImVec2& pos, const ImVec2& size); // the card, inside the inspector's rectangle; once a frame
void scene(ImDrawList* dl, const ImVec2& a, const ImVec2& b, Id id, float t, bool tiny, float alpha = 1.f,
           ImU32 back = 0); // back: the colour behind it, for round corners

} // namespace omsi::ui::demo

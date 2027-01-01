#pragma once
// Where each picture is on f4_casa_malla.dds: edges_sheet.cpp draws them there, edges.cpp puts them on what it makes.

namespace omsi::routegen::edges {

constexpr int kSheetW = 1024, kSheetH = 2048;
struct Band {        // it repeats along
    int y, h;        // its rows
    double tall, wide; // the metres it is high, and that the sheet's width is of it
};
enum BandId { bLink, bTown, bIron, bStone, bConcrete, bLawn, bBeam, bCap, bStep, kBandCount };
constexpr Band kBands[kBandCount] = {{0, 256, 2.0, 4.0},    {256, 128, 1.1, 4.0},  {384, 128, 1.9, 4.0},   {960, 192, 2.0, 8.0}, {1152, 160, 2.0, 8.0},
                                     {1760, 128, 2.0, 8.0}, {1888, 32, 0.32, 8.0}, {1920, 32, 0.25, 8.0}, {1952, 64, 0.5, 8.0}};
struct Cell {
    int x, y, w, h;
};
constexpr double kLeafWide = 1.6, kLeafTall = 1.2; // a bush: 0 dark, 1 light, 2 in flower, 3 tall dry grass
constexpr Cell kLeaves[4] = {{0, 512, 256, 192}, {256, 512, 256, 192}, {512, 512, 256, 192}, {768, 512, 256, 192}};
constexpr Cell kCanopy{0, 704, 512, 256}, kRock{512, 704, 512, 256};                                                 // 4 x 2 m
constexpr Cell kRender[4] = {{0, 1312, 256, 128}, {256, 1312, 256, 128}, {512, 1312, 256, 128}, {768, 1312, 256, 128}}; // 4 x 2.4 m
constexpr Cell kBlock[2] = {{0, 1440, 512, 160}, {512, 1440, 512, 160}};                                             // 4 x 2.4 m: blocks, bricks
constexpr Cell kBoards{512, 2016, 512, 32};                                                                         // 4 x 2.4 m, upright boards
constexpr Cell kGates[4] = {{0, 1600, 256, 160}, {256, 1600, 256, 160}, {512, 1600, 256, 160}, {768, 1600, 256, 160}}; // 3 x 2.2 m
enum Plain { pSteel, pBlack, pWhite, pStone, pGreen, pRed, pYellow, pWood, pGlass, kPlains };
constexpr Cell plain_cell(int k) { return {k * 32, 2016, 32, 32}; }

} // namespace omsi::routegen::edges

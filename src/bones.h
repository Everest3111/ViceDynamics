// The skeleton drawn over the picture (Show Bones): which bones are joined, in the importer's colours, and the drawing itself.
// Nothing here changes a pose. Everything is drawn through three functions the caller gives, so it can be tested without the game.
#pragma once
#include "tail.h"
namespace bones {
using tail::V; using tail::Q;
enum Kind : uint8_t { kTrunk, kLimb, kMoves, kFinger };                     // white; yellow; green: shoulders, feet, head and what the plugin moves; white
constexpr uint32_t kColor[] = {0xF1F6F8FF, 0xF3E36BFF, 0x6FE3B4FF, 0xF1F6F8FF}, kEdge = 0x0A1A22FF;
struct Pair { uint16_t from, to; uint8_t kind; };                           // the game's numbers of the two bones
constexpr Pair kPair[] = {
    {0xDB88, 0xFFC6, 0}, {0xFFC6, 0xD750, 1}, {0xD750, 0xB18E, 1}, {0xB18E, 0xCF59, 2}, {0xDB88, 0x1AE4, 0}, {0x1AE4, 0xA930, 1}, {0xA930, 0x836E, 1}, {0x836E, 0xA139, 2},
    {0xDB88, 0x384A, 0}, {0x384A, 0x384B, 0}, {0x384B, 0x384C, 0}, {0x384C, 0x384D, 0}, {0x384D, 0x384E, 0}, {0x384E, 0x384F, 0}, {0x384F, 0x3850, 0}, {0x3850, 0x7612, 0},
    {0x7612, 0x93F1, 2}, {0x93F1, 0xD1AB, 1}, {0xD1AB, 0x872E, 1}, {0x872E, 0xA1BB, 3}, {0xA1BB, 0xA1BC, 3}, {0xA1BC, 0xA1BD, 3}, {0x872E, 0xA16B, 3}, {0xA16B, 0xA16C, 3},
    {0xA16C, 0xA16D, 3}, {0xA16D, 0xA16E, 3}, {0x872E, 0xA15B, 3}, {0xA15B, 0xA15C, 3}, {0xA15C, 0xA15D, 3}, {0xA15D, 0xA15E, 3}, {0x872E, 0xA18B, 3}, {0xA18B, 0xA18C, 3},
    {0xA18C, 0xA18D, 3}, {0xA18D, 0xA18E, 3}, {0x872E, 0xA17B, 3}, {0xA17B, 0xA17C, 3}, {0xA17C, 0xA17D, 3}, {0xA17D, 0xA17E, 3}, {0x3850, 0x37CB, 0}, {0x37CB, 0x37CC, 0},
    {0x37CC, 0x37CD, 0}, {0x37CD, 0x5226, 0}, {0x3850, 0xD612, 0}, {0xD612, 0xB3F1, 2}, {0xB3F1, 0xD3AB, 1}, {0xD3AB, 0x590E, 1}, {0x590E, 0x41BB, 3}, {0x41BB, 0x41BC, 3},
    {0x41BC, 0x41BD, 3}, {0x590E, 0x416B, 3}, {0x416B, 0x416C, 3}, {0x416C, 0x416D, 3}, {0x416D, 0x416E, 3}, {0x590E, 0x415B, 3}, {0x415B, 0x415C, 3}, {0x415C, 0x415D, 3},
    {0x415D, 0x415E, 3}, {0x590E, 0x418B, 3}, {0x418B, 0x418C, 3}, {0x418C, 0x418D, 3}, {0x418D, 0x418E, 3}, {0x590E, 0x417B, 3}, {0x417B, 0x417C, 3}, {0x417C, 0x417D, 3},
    {0x417D, 0x417E, 3}};
constexpr int kMostJoints = 160, kMostPieces = 160;
struct Piece { int16_t from, to; uint8_t kind; V tip; };                    // TO -1: the end is TIP, against FROM's own turn
constexpr float kThick[] = {0.022f, 0.026f, 0.020f, 0.008f};                // metres, for the bars

// Where a point of the body's own space is in the world. M: right, ahead, up, place; the place counts from the corner of a map tile 32 metres
// wide, whose number stands behind it.
inline V world(const float* m, V p) {
    int16_t tile[2];
    memcpy(tile, m + 15, 4);
    return {m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12] + 32.f * tile[0], m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13] + 32.f * tile[1], m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]};
}

struct Shown { int joints = 0, pieces = 0; Piece piece[kMostPieces]; V at[kMostJoints]; Q turn[kMostJoints]; bool there[kMostJoints]; };
// SEE(world, xy): is it on the screen, and where, in units. LINE(x0, y0, x1, y1, width, colour). Returns how many pieces were drawn.
template <class See, class Line>
int draw(const Shown& s, const float* m, bool bars, bool fingers, const See& see, const Line& line) {
    if (s.joints <= 0 || s.joints > kMostJoints || s.pieces < 0 || s.pieces > kMostPieces) return 0;
    static thread_local float xy[kMostJoints][2];
    static thread_local bool seen[kMostJoints];
    int first = -1;
    for (int i = 0; i < s.joints; ++i) {
        seen[i] = s.there[i] && tail::ok(s.at[i]) && see(world(m, s.at[i]), xy[i]);
        if (seen[i] && first < 0) first = i;
    }
    if (first < 0) return 0;
    // Units to a metre there: three steps along the axes, seen from any side, are together as long as two of them seen straight on.
    float unit = 0;
    int steps = 0;
    for (const V a : {V{0.1f, 0, 0}, V{0, 0.1f, 0}, V{0, 0, 0.1f}}) {
        float to[2];
        if (!see(world(m, s.at[first] + a), to)) continue;
        const float x = to[0] - xy[first][0], y = to[1] - xy[first][1];
        unit += x * x + y * y, ++steps;
    }
    unit = steps ? std::sqrt(unit * 1.5f / float(steps)) * 10 : 0;
    int drawn = 0;
    // The edges first, all of them, so no bar's edge cuts through its neighbour; far down the limbs before the trunk doesn't matter then.
    for (int pass = bars ? 0 : 1; pass < 2; ++pass)
        for (int i = 0; i < s.pieces; ++i) {
            const Piece& p = s.piece[i];
            if ((p.kind == kFinger && !fingers) || p.from < 0 || p.from >= s.joints || p.to >= s.joints || !seen[p.from]) continue;
            float end[2];
            if (p.to >= 0) {
                if (!seen[p.to]) continue;
                end[0] = xy[p.to][0], end[1] = xy[p.to][1];
            } else if (!see(world(m, s.at[p.from] + tail::rot(s.turn[p.from], p.tip)), end)) continue;
            const float x = end[0] - xy[p.from][0], y = end[1] - xy[p.from][1];
            if (!(x * x + y * y > 0.25f) || !(x * x + y * y < 4e6f)) continue;        // nothing to see, or right at the camera
            const float wide = bars ? std::fmax(2.f, std::fmin(40.f, unit * kThick[p.kind & 3])) : 1.6f;
            line(xy[p.from][0], xy[p.from][1], end[0], end[1], pass ? wide : wide + std::fmax(1.5f, wide * 0.3f), pass ? kColor[p.kind & 3] : kEdge);
            drawn += pass;
        }
    return drawn;
}
}  // namespace bones

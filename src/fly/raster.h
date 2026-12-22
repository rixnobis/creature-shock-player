// Drawing into the 320 x 200 picture: polygons, scaled sprites, the display list and background pictures.
#pragma once
#include "types.h"

namespace fly {

constexpr i32 ScreenWidth = 320;
constexpr i32 ScreenHeight = 200;

struct Corner {
    i32 x, y;
    i32 u, v;  // texel
};
struct Edge {
    Corner a, b;
};
constexpr i32 MaxEdges = 8;  // a quad and one more edge for each border of the picture

// One side of a textured polygon on the way down: x in 1/64 pixel, u and v in 1/256 texel. The step is for one row.
struct Side {
    i16 x, xStep;
    i16 u, uStep;
    i16 v, vStep;
};
static_assert(sizeof(Side) == 12);

constexpr i32 MaxFaces = 2000;
FLY_VAR(Face, firstFace, 0xe6518);  // the store
FLY_VAR(Face, blankFace, 0x10b6f8);
FLY_VAR(i32, listedFaces, 0x79b9c);  // how many are in the display list
FLY_VAR(i32, usedFaces, 0x79ba0);    // how many of the store are taken
// A face starts with its link to the next one, so the list's head and the last face are both a place for a link.
FLY_VAR(Ptr<Face>, displayList, 0x10b74c);
FLY_VAR(Ptr<Ptr<Face>>, lastLink, 0x10b744);
FLY_VAR(Ptr<Ptr<Face>>, firstLink, 0x10b748);

FLY_VAR(i32, viewSize, 0xbc8e4);  // the player's choice of a smaller view: 0 full, 1 7/8, 2 3/4, 3 5/8, 4 half

FLY_VAR(Ptr<u8>, drawTarget, 0xbe64c);   // the picture sprites and stars are drawn into
FLY_VAR(Ptr<u8>, videoMemory, 0xbe668);  // the one on show

// The scene is computed for square pixels, those of the picture are taller: rows * 210 / 256.
constexpr i32 RowScale = 210;

// A length in the smaller view, and a position in it.
inline i32 shrink(i32 v) {
    switch (viewSize) {
        case 1: return v - (v >> 3);
        case 2: return v - (v >> 2);
        case 3: return v - (v >> 3) - (v >> 2);
        case 4: return v >> 1;
        default: return v;
    }
}
inline bool smallView() { return viewSize >= 1 && viewSize <= 4; }
inline i32 shrinkX(i32 x) { return smallView() ? shrink(x) + 20 * viewSize : x; }
inline i32 shrinkY(i32 y) {
    constexpr i32 border[] = {0, 12, 25, 38, 50};
    return smallView() ? shrink(y) + border[viewSize] : y;
}

}  // namespace fly

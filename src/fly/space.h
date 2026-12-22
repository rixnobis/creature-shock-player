// Points on screen, the stars, and the shared textures of the models.
#pragma once
#include "world.h"

namespace fly {

struct Corners {
    Point at[4];
};
FLY_VAR(Corners, spareCorners, 0x10b6d8);  // of the face at hand, clockwise from the top left

struct Star {
    Node node;
    Vec at;
    i32 unknown14;
    i32 expires;  // never looked at
};
static_assert(sizeof(Star) == 0x1c);
FLY_VAR(Pool, starPool, 0x753a4);
FLY_VAR(Ptr<Node>, stars, 0xc0394);
FLY_VAR(u32, starNoise, 0xc0398);  // position in the noise table
using NoiseTable = i32[256];
FLY_VAR(NoiseTable, noiseTable, 0xc09a4);  // numbers of 12 bits
FLY_VAR(i32, starNearest, 0xc039c);
FLY_VAR(i32, nextStarZ, 0xc03a0);

// Lookup tables of 16-bit values, made at the start of a mission.
FLY_VAR(Ptr<u16>, arcSineTable, 0xbfd48);     // of -1 to 1 in 256 steps
FLY_VAR(Ptr<u16>, arcTangentTable, 0xbfd4c);  // of 0 to 1 in 512 steps
FLY_VAR(Ptr<u16>, sineTable, 0xbfd50);        // a quarter turn in 8192 steps

FLY_VAR(Matrix, identity, 0x754c0);
FLY_VAR(Matrix, modelToCamera, 0xe1e94);  // of the object that is drawn

// The textures of all models of a mission are one picture 256 wide, cut into sheets of 256 lines.
constexpr i32 SheetLines = 256;
constexpr i32 SheetCount = 4;
FLY_VAR(SpriteDef, textureFiles, 0x755c4);    // the first of two, one for each mission
FLY_VAR(Ptr<SpriteDef>, textureFile, 0xd2b40);
FLY_VAR(Cel, textureCel, 0x755a0);            // the only cel of both files
FLY_VAR(Ptr<Image>, textureImage, 0x7565c);
FLY_VAR(Image, textureSheets, 0xc6310);       // the first of four

struct CanyonTextures {
    i32 unknown0[8];
    Ptr<TextureSet> textures;  // 0x20
    u32 textureCount;
    i32 unknown28[9];
    union {
        u32 flags;  // 0x4c, 1: loaded
        u8 flagBytes[4];
    };
};
static_assert(sizeof(CanyonTextures) == 0x50);

}  // namespace fly

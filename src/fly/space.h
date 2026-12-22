// Points on screen, the stars, and the shared textures of the models.
#pragma once
#include "types.h"

namespace fly {

struct ScreenPoint {
    i32 x, y;
};
FLY_VAR(ScreenPoint, turnedCorner, 0x10b6d8);  // the first of four, clockwise from the top left

// A corner of a model in camera space.
struct ModelPoint {
    Vec at;
    i32 used;  // 0: no visible quad needs it, negative: end of the array
};
struct ScreenVertex {
    enum State { Unused = 1, Behind = 2, Visible = 4 };
    i32 x, y;
    i32 state;
};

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
FLY_VAR(i32, noiseTable, 0xc09a4);  // 256 numbers of 12 bits
FLY_VAR(i32, starNearest, 0xc039c);
FLY_VAR(i32, nextStarZ, 0xc03a0);

// Lookup tables of 16-bit values, made at the start of a mission.
FLY_VAR(Ptr<u16>, arcSineTable, 0xbfd48);
FLY_VAR(Ptr<u16>, arcTangentTable, 0xbfd4c);
FLY_VAR(Ptr<u16>, sineTable, 0xbfd50);  // a quarter turn

FLY_VAR(Matrix, identity, 0x754c0);
FLY_VAR(Matrix, modelToCamera, 0xe1e94);
FLY_VAR(Ptr<Matrix>, objectMatrix, 0xd2b44);

// The textures of all models of a mission are one picture 256 wide, cut into sheets of 256 lines.
constexpr i32 SheetLines = 256;
constexpr i32 SheetCount = 4;
FLY_VAR(i32, textureStage, 0x75320);          // same as `stage`
FLY_VAR(SpriteDef, textureFiles, 0x755c4);    // the first of two, one for each mission
FLY_VAR(Ptr<SpriteDef>, textureFile, 0xd2b40);
FLY_VAR(Cel, textureCel, 0x755a0);            // the only cel of both files
FLY_VAR(Ptr<Image>, textureImage, 0x7565c);
FLY_VAR(Image, textureSheets, 0xc6310);       // the first of four
FLY_VAR(ModelDef, sparkModel, 0xb20f8);

struct CanyonTextures {
    i32 unknown0[8];
    Ptr<TextureSet> textures;  // 0x20
    u32 textureCount;
    i32 unknown28[9];
    u32 flags;  // 0x4c, 1: loaded
};
static_assert(sizeof(CanyonTextures) == 0x50);

}  // namespace fly

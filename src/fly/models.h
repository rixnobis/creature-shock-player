// 3D models, sprites of objects, and the depth-sorted lists a frame is drawn from.
#pragma once
#include <cstddef>

#include "functions.h"

namespace fly {

struct Point {
    i32 x, y;
};
struct Corners {
    Point at[4];
};

// How things darken with distance, and how far away textures are still worth drawing.
struct LightRange {
    i32 nearest, farthest;
    i32 shift;  // distance >> shift gives 32 steps
    i32 textureFar, textureNear;  // limit at full and at medium texture detail
    i32 unknown14;
};
static_assert(sizeof(LightRange) == 0x18);

// A face waiting to be drawn, farthest first.
struct FaceNode {
    Ptr<FaceNode> next;
    i32 depth;
    Ptr<Face> face;
};
constexpr u32 MaxFaceNodes = 1000;
constexpr int BucketCount = 8;

enum DrawKind : u32 { OneFace = 1, SortedFaces = 2, ListedFaces = 4 };

// One object of the frame.
struct DrawItem {
    Ptr<DrawItem> next;
    u32 kind;
    i32 depth;
    union {
        Ptr<Face> face;
        Ptr<Ptr<FaceNode>> buckets;  // BucketCount lists, farthest first
        Ptr<FaceNode> faces;
    };
};
static_assert(sizeof(DrawItem) == 0x10);
constexpr u32 MaxDrawItems = 0x114;

struct DrawList {
    Ptr<DrawItem> first, last;
};
// Drawn in the order distant, models and sprites (merged by depth), overlay. A model may ask for any of them.
enum DrawLayer { ModelLayer, SpriteLayer, DistantLayer, OverlayLayer };

// A corner of a model in camera space, in the layout of models that are culled before they are turned (ModelDef flag
// 0x10). Others have plain Vecs in the same memory.
struct ViewPoint {
    Vec at;
    i32 wanted;  // -1 ends the array
};
static_assert(sizeof(ViewPoint) == 0x10);

// A list of planes that bounds a model for hits. `plane` holds the number of a quad until preparePlanes().
#pragma pack(push, 1)
struct BoundPlane {
    u8 kind;  // 0 ends the list
    union {
        i32 quad;
        struct {
            Vec normal;
            i32 d;
        };
    };
};
#pragma pack(pop)
static_assert(sizeof(BoundPlane) == 0x11);
struct BoundShape {
    Ptr<BoundPlane> planes;
    Ptr<ModelDef> model;
};

// A wide picture behind everything that shifts with the camera.
struct Panorama {
    i32 unknown0;
    i32 height;
    i32 unknown8[16];
    i32 cameraRangeX, cameraRangeY;  // 0x48, the camera position that gives the full shift
    i32 horizon;                     // 0x50
    i32 shiftY;                      // 0x54
    i32 unknown58;
    i32 perPitch, perYaw;  // 0x5c, pixels for 8 degrees
    i32 unknown64[2];
    i32 lastX;  // 0x6c
    i32 unknown70[2];
    u8 picture[0x14];  // 0x78
    i32 middleX;       // 0x8c
    i32 shiftX;        // 0x90
    u32 kind;          // 0x94, 1 = shown
};
static_assert(offsetof(Panorama, cameraRangeX) == 0x48 && offsetof(Panorama, lastX) == 0x6c &&
              offsetof(Panorama, kind) == 0x94);

// The owner of a sprite that hangs far away and moves less than the camera does.
struct DistantBehaviour : Behaviour {
    Vec at;         // 0x30
    i32 slowness;   // 0x3c, the camera counts for 1 / slowness
};

struct Waypoint {
    Node node;
    u32 kind;
    Vec pos;
};
static_assert(sizeof(Waypoint) == 0x18);

constexpr i32 Degree = 0xb6;  // angles have 16 bits a turn

FLY_VAR(Ptr<ModelDef>, canyonModels, 0x75660);  // 37 of them
FLY_VAR(Ptr<ModelDef>, otherModels, 0x756f4);   // 37 too
FLY_VAR(Ptr<ModelDef>, canyonModels2, 0x87bf8);  // the same canyon models again
constexpr int CanyonModelCount = 37, OtherModelCount = 37;

FLY_VAR(u8, planesPrepared, 0x75788);
FLY_VAR(BoundShape, boundShapes, 0x7ac22);
constexpr int BoundShapeCount = 37;

FLY_VAR(i16, textureDetail, 0x7578c);  // 0 best .. 2 none
FLY_VAR(i32, textureOfShade, 0x7578e);  // [32], the level of a TextureSet
FLY_VAR(Fn, quadDrawers, 0x7580e);      // [3][13], for each texture detail
constexpr int QuadDrawerCount = 13;
FLY_VAR(LightRange, lightRanges, 0x758b6);  // [4]
constexpr int LightRangeCount = 4;
FLY_VAR(Vec, sunDirection, 0x75916);
FLY_VAR(i32, celOfView9, 0x75966);   // [3][3]
FLY_VAR(i32, celOfView25, 0x7598a);  // [5][5]
FLY_VAR(i32, celOfShip, 0x759ee);    // [7][7]

FLY_VAR(Vec, cameraAngle, 0xc0ea4);
FLY_VAR(Ptr<Matrix>, objectMatrix, 0xd2b44);
FLY_VAR(i32, modelVertexCount, 0xd2b80);
FLY_VAR(i32, turnedVertexCount, 0xd2b84);
FLY_VAR(i32, modelQuadCount, 0xd2b88);
FLY_VAR(i32, facingQuadCount, 0xd2b8c);
FLY_VAR(i32, quadFacing, 0xd2b90);  // [1000]
FLY_VAR(Vec, viewVertices, 0xd3b30);
FLY_VAR(ViewPoint, viewPoints, 0xd3b30);
FLY_VAR(FaceNode, faceNodes, 0xd709c);            // [MaxFaceNodes]
FLY_VAR(Ptr<FaceNode>, bucketStore, 0xd9f7c);     // [MaxDrawItems][BucketCount]
FLY_VAR(Vec, screenVertices, 0xdf0dc);            // x, y, 4 = in front of the camera
FLY_VAR(DrawList, drawLists, 0xe0cfc);            // one for each DrawLayer
FLY_VAR(u32, drawItemCount, 0xe0d1c);
FLY_VAR(DrawItem, drawItems, 0xe0d20);            // [MaxDrawItems]
FLY_VAR(i32, modelDepth, 0xe1e60);
FLY_VAR(u32, faceNodeCount, 0xe1e68);
FLY_VAR(i32, modelBrightness, 0xe1e6c);
FLY_VAR(i32, bucketDepth, 0xe1e70);
FLY_VAR(u32, bucketSetCount, 0xe1e78);
FLY_VAR(u32, modelVariant, 0xe1e80);
FLY_VAR(Ptr<u8>, paletteOfColour, 0xe1e88);  // palette index of a 5:5:5 colour
FLY_VAR(i32, modelUnknown14, 0xe1e8c);
FLY_VAR(Ptr<ModelDef>, drawnModel, 0xe1e90);
FLY_VAR(Matrix, viewMatrix, 0xe1e94);  // object to camera
FLY_VAR(Vec, modelSun, 0xe1eb8);       // sunDirection seen from the object
FLY_VAR(Ptr<LightRange>, lightRange, 0xe1ec8);
FLY_VAR(u8, modelMarked, 0xe1ecc);
FLY_VAR(Corners, spareCorners, 0x10b6d8);
FLY_VAR(Pool, waypointPool, 0x7ade0);

// Where a store is full the game goes on with address 0 and writes there.
template <class T>
T* orZero(T* p) {
    return &at<T>(addressOf(p));
}

DrawItem* newDrawItem();

}  // namespace fly

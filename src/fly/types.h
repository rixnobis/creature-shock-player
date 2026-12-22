// What the flying missions keep in memory. Field names are ours; every offset is the original's.
#pragma once
#include "mem.h"

namespace fly {

struct Vec {
    i32 x, y, z;
};
inline Vec operator+(const Vec& a, const Vec& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator-(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec& operator+=(Vec& a, const Vec& b) { return a = a + b; }
inline Vec& operator-=(Vec& a, const Vec& b) { return a = a - b; }
inline i32 dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline i32 magnitude(i32 v) { return v < 0 ? -v : v; }

struct Matrix {
    i32 m[3][3];  // 1.0 = 0x7fff, shifts by 15
};

// Doubly linked list node; `prev` points at the previous node or at the list's head pointer (0xdead in a pool).
struct Node {
    Ptr<Node> next;
    Ptr<Node> prev;
};

// Fixed store of equal records, see take() and giveBack().
struct Pool {
    Ptr<Node> free;
    Ptr<u8> store;
    u32 size;
    u32 freeCount;
    u32 count;
};

struct Image {  // a picture out of an .ANL file, 0 is transparent
    i16 w, h;
    i16 ax, ay;
    Ptr<u8> pixels;
};

// One entry of the frame's display list (0x4c bytes).
struct Face {
    Ptr<Face> next;
    Vec at;       // sprites: x, y on screen, z = scale (0x100 = 1)
    i32 pad[5];   // (x, y) of four corners start at `at` for polygons: use corner()
    i32 uv[8];    // u, v of four corners
    union {
        u32 flags;  // 1 textured, 2 flat, 4 textured or flat, 8 sprite, 0x80 (byte 1 = colour) ...
        u8 flagBytes[4];
    };
    Ptr<Image> image;
    i32* corner(int i) { return &at.x + 2 * i; }
};
static_assert(sizeof(Face) == 0x4c);

struct AnimStep {
    i32 time;
    i32 cel;
};
struct Sequence {
    u32 count;
    Ptr<AnimStep> steps;
};
struct Cel {  // 0x24 bytes
    i32 unknown0[4];
    Ptr<Face> face;
    i32 mayBeFreed;  // only the lowest byte counts
    i32 unknown18[3];
};
static_assert(sizeof(Cel) == 0x24);

// Description of a sprite: a constant in the program, `loaded` once its .ANL file is in.
struct SpriteDef {
    Ptr<char> file;
    Ptr<char> directory;
    i32 scale;
    i32 radius;
    i32 hitRadius;
    u32 celCount;
    u32 sequenceCount;
    Ptr<Cel> cels;
    Ptr<Sequence> sequences;
    union {
        u32 flags;  // byte 1 bit 7: loaded; 0x40: animation runs on time instead of frames; 7: views; 0x38: palette
        u8 flagBytes[4];
    };
};

// ---- 3D models ----

struct Quad;
struct TextureSet {  // one texture for each of three levels of light
    struct {
        Ptr<Face> face;
        i32 used;
        i32 unknown[3];
    } level[3];
};
static_assert(sizeof(TextureSet) == 0x3c);

struct Quad {  // 0x40 bytes. The corner pointers are indices until linkCorners()
    Vec normal;
    i32 d;
    Ptr<Vec> view[4];    // 0x10, corners in camera space, in viewVertices
    Ptr<Vec> screen[4];  // 0x20, corners on screen, in screenVertices
    Fn draw;             // 0x30, returns a Face
    u32 flags;           // 0x34, 0xf: which of quadDrawers, 0x10: triangle or flat
    Ptr<TextureSet> texture;  // 0x38, an index until linkTextures()
    i32 colour;               // 0x3c, 5:5:5 or a palette index
};
static_assert(sizeof(Quad) == 0x40);

struct Mesh {
    i32 quadCount;
    i32 vertexCount;
    i32 shift;
    Ptr<i16> vertices;  // x y z
    Ptr<Quad> quads;
    i32 unknown14;
};
struct MeshSet {
    Mesh detail[3];
};
static_assert(sizeof(MeshSet) == 0x48);

struct BoundShape;
struct ModelDef {
    Ptr<char> file;
    Ptr<char> directory;
    union {
        u32 flags;  // 4: from copyModel(), 8, 0x10: draw path, 0x40 0x80 0x100 0x200: prepared, 0x1c00: light table,
                    // 0x2000: fades with distance, 0x4000: texture flags, 0x8000: its textures are loaded
        u8 flagBytes[4];
    };
    i32 radius;
    i32 hitRadius;
    i32 unknown14;
    u32 meshCount;
    u32 sequenceCount;
    u32 textureCount;
    Ptr<MeshSet> meshes;
    Ptr<Sequence> sequences;
    Ptr<TextureSet> textures;
    Ptr<BoundShape> hitShape;  // an index into boundShapes until linkHitShape()
};

// State of an animation, inside Object at 0x70: of a sprite, or of a model.
struct Animation {
    union {
        Ptr<SpriteDef> def;
        Ptr<ModelDef> model;
    };
    Ptr<Sequence> sequence;
    i32 step;
    i32 timer;
    union {
        Ptr<Cel> cel;
        Ptr<MeshSet> meshes;
    };
    Ptr<Mesh> mesh;  // the detail level in use
};
static_assert(sizeof(Animation) == 0x18);

struct Motion {  // 0x54 bytes, in motionPool
    Node node;
    union {
        u32 flags;  // 2, 4 move, 8 per time, 0x10 with the ship, 0x20 along own axes, 0x40 has speed, 0x80 accelerates,
                    // 0x100 turns, 0x200 turn accelerates, 0xc00 animate, 0x1000 animation ended, 0x2000 falls, 0x4000 off
        u8 flagBytes[4];
    };
    Vec step;       // 0xc, of this frame
    Vec speed;      // 0x18
    Vec ownSpeed;   // 0x24, along the object's axes
    Vec accel;      // 0x30
    Vec turn;       // 0x3c
    Vec turnAccel;  // 0x48
};
static_assert(sizeof(Motion) == 0x54);

struct Behaviour;
struct Collider;

struct Object {  // 0xb0 bytes, in objectPool
    Node node;
    Ptr<Object> parent;
    Ptr<Node> children;  // head of a list of Object
    union {
        u32 flags;  // 3: 0 sprite, 2 model; 4 invisible; 0x3f0 outside the view; byte 3: 0x10 camera space,
                    // 0x20 matrix valid, 0x40 fixed roll
        u8 flagBytes[4];
    };
    Vec world;       // 0x14
    Vec worldAngle;  // 0x20
    Vec pos;         // 0x2c, relative to the parent
    Vec angle;       // 0x38, 16 bits a turn
    Matrix matrix;   // 0x44, see worldMatrix()
    Ptr<Motion> motion;         // 0x68
    Ptr<i32> liveCount;         // 0x6c, decremented when the object goes
    Animation anim;             // 0x70
    Fn draw;                    // 0x88
    Ptr<Behaviour> behaviour;   // 0x8c
    Ptr<Collider> colliders;    // 0x90
    i32 drawScale;              // 0x94
    i32 radius;                 // 0x98
    i32 size;                   // 0x9c
    i32 sizeRatio;              // 0xa0
    u32 flags2;                 // 0xa4
    char name[8];               // 0xa8
};
static_assert(sizeof(Object) == 0xb0);

// What a collider has met.
struct HitResult {
    Ptr<Object> other;
    Vec push;  // the direction of the hit, or the sum of all pushes for a collider that takes them
    i32 depth;
};

// What an object is hit with. In colliderPool and one of the four colliderLists.
struct Collider {
    Node node;
    union {
        u32 flags;  // byte 1: which of the four kinds it meets; byte 2, 3: results (0x80.. hit, destroyed)
        u8 flagBytes[4];
    };
    Ptr<Object> object;  // 0xc
    Vec offset;          // 0x10
    i32 shapeKind;       // 0x1c: 0 sphere, 1 box, ...
    Ptr<void> shape;     // 0x20
    HitResult hit;       // 0x24
    i32 radius;          // 0x38
    i32 health;          // 0x3c
    i32 damage;          // 0x40
};

// A piece of the canyon of the second mission.
struct TrackShape;
struct Spawn;
#pragma pack(push, 2)
struct Track {
    union {
        u32 flags;
        u8 flagBytes[4];
    };
    Ptr<Track> next[2];
    Ptr<Track> before[2];
    Ptr<TrackShape> shape;
    Vec pos;
    u16 spawnCount;
    Ptr<Spawn> spawns;
};
#pragma pack(pop)
static_assert(sizeof(Track) == 0x2a);
struct TrackShape {
    ModelDef model;
    i32 left, right, top, bottom;  // 0x34
    i32 from, to;                  // 0x44, along z
};
static_assert(sizeof(TrackShape) == 0x4c);

struct View {
    i32 unknown0[5];
    i32 nearest, farthest;        // 0x14
    i32 unknown1c[2];
    i32 halfWidth, halfHeight;    // 0x24, how far the ship may go
    i32 seenWidth, seenHeight;    // 0x2c
};
struct Scenery {  // the star field of the first mission
    u32 flags;    // 1 = on
    Fn start, step;
    Ptr<View> view;
};
FLY_VAR(Ptr<Scenery>, scenery, 0x75460);

// What drives an object, one call a frame. newBehaviour() makes one of any size; the list is `behaviours`.
struct Behaviour {
    Node node;
    u32 size;
    Fn step;
    u32 flags;  // 1 = to be removed
    u32 state;
    i32 counter;  // the owner's own
    i32 time;
    Ptr<Object> object;  // 0x20
    Ptr<Behaviour> children;  // 0x24
    char name[8];             // 0x28
    // the owner's own data from 0x30
};
static_assert(sizeof(Behaviour) == 0x30);

FLY_VAR(i32, stage, 0x7531c);      // 0 or 1
FLY_VAR(i32, stageCopy, 0x75320);  // the same number
FLY_VAR(i32, difficulty, 0x75324);
FLY_VAR(i32, stageDifficulty, 0x76a18);  // the one the mission began with
FLY_VAR(i32, frameTime, 0xc6308);   // length of this frame, 1/32768 s about (1092 at 30 frames a second)
FLY_VAR(i32, now, 0xc630c);         // sum of frameTime
FLY_VAR(Ptr<Behaviour>, player, 0x75374);
FLY_VAR(Ptr<Object>, ship, 0x75370);
FLY_VAR(Vec, camera, 0xc0dd8);
FLY_VAR(Matrix, cameraMatrix, 0xc0e74);
FLY_VAR(Ptr<u8>, backbuffer, 0xbe65c);
FLY_VAR(Pool, motionPool, 0x7549c);
FLY_VAR(Pool, objectPool, 0x7558c);

}  // namespace fly

// What moves the objects, and the order they are drawn in.
#pragma once
#include "types.h"

namespace fly {

// A number that runs through a table, one entry a frame. In cyclePool and `cycles`.
struct Cycle {
    Node node;
    u32 owner;
    i32 count;
    i32 index;
    Ptr<u32> table;
    Ptr<u32> target;
};
static_assert(sizeof(Cycle) == 0x1c);

struct Camera : Behaviour {
    Vec angle;             // 0x30
    i32 distance;          // 0x3c, behind the followed object
    Ptr<Object> followed;  // 0x40
    Ptr<Track> track;      // 0x44, the piece of the canyon the camera is in
    Vec middle;            // 0x48, of the canyon where the camera is
    Vec nextMiddle;        // 0x54, of the canyon where the next piece begins
    u8 turning;            // 0x60, bit 0: `sideways` and `upwards` are set
    i32 sideways;          // 0x64, speeds towards nextMiddle
    i32 upwards;           // 0x68
};
static_assert(sizeof(Camera) == 0x6c);

// The sound effects, see loadSounds().
FLY_VAR(Ptr<u8>, enemyLaserSound, 0xc0da4);
FLY_VAR(Ptr<u8>, laserSound, 0xc0da8);
FLY_VAR(Ptr<u8>, bigExplosionSound, 0xc0dac);
FLY_VAR(Ptr<u8>, explosionSound, 0xc0db0);
FLY_VAR(Ptr<u8>, engineSound, 0xc0db4);
FLY_VAR(Ptr<u8>, smallExplosionSound, 0xc0db8);

// An object that is in view this frame. In sightingPool and `sightings`, the farthest first.
struct Sighting {
    Node node;
    Ptr<Object> object;
    Vec at;  // in camera space
};
static_assert(sizeof(Sighting) == 0x18);

template <class T>
T* as(Node* n) {
    return reinterpret_cast<T*>(n);
}
template <class T>
T* nextOf(T* t) {
    return as<T>(t->node.next);
}

// The names of objects and behaviours are texts in the program. This copies the first `length` bytes of one. A name has
// room for eight; the ninth of one that is longer lands in the field behind it, as it did in the original.
inline void setName(char* name, u32 text, u32 length) { memcpy(mem + addressOf(name), mem + text, length); }
// Copies the whole text and the 0 at its end.
inline void copyName(char* name, u32 text) {
    const u8* from = mem + text;
    while ((*name++ = char(*from++))) {
    }
}

// Links a behaviour and the object it drives.
inline void connect(Behaviour* b, Object* o) {
    b->object = o;
    o->behaviour = b;
}

constexpr i32 Degree = 0xb6;  // angles have 16 bits a turn

// A place to fly to.
struct Target {
    union {
        u32 flags;  // 1 = coming closer, 2 = has been passed
        u8 flagBytes[4];
    };
    Vec at;
    i32 distance;  // in the last frame
};
static_assert(sizeof(Target) == 0x14);

// How a craft may turn. Factors are in 1/256.
struct Steering {
    i32 maxPitch;
    i32 maxYaw;       // 0 = no limit
    i32 maxRoll;      // times the speed
    i32 rollForYaw;   // times the yaw still missing
    i32 pitchSpeed;   // times the speed; an angle a second for turnTowards
    i32 yawForRoll;   // times the roll: a craft that leans over flies a curve
    i32 rollSpeed;    // an angle a second
    i32 pitchShift;   // how fast the last bit of a turn is done
    i32 yawShift;
    i32 rollShift;
};
static_assert(sizeof(Steering) == 0x28);

enum MotionFlag : u32 {
    Moves = 2,
    MovesOnce = 4,
    OnTime = 8,  // speeds are for a second, not for a frame
    WithShip = 0x10,
    AlongOwnAxes = 0x20,
    HasSpeed = 0x40,
    Accelerates = 0x80,
    Turns = 0x100,
    TurnAccelerates = 0x200,
    Animates = 0x400,
    AnimatesOnce = 0x800,
    AnimationEnded = 0x1000,
    Falls = 0x2000,
    MotionOff = 0x4000,
};

enum ObjectFlag : u32 {
    KindMask = 3,  // 0 sprite, 2 model
    Invisible = 4,
    TooNear = 0x10,
    TooFar = 0x20,
    OutSideways = 0xc0,
    OutUpOrDown = 0x300,
    OutOfView = 0x3f0,
    WasOutOfView = 0x400,
    EnemyObject = 0x5000,  // what most enemies have: the second list of colliders, and the second group for hits
    EndsWithAnimation = 0x20000,
    Gone = 0x1000000,
    OnShow = 0x4000000,
    InCameraSpace = 0x10000000,
    MatrixValid = 0x20000000,
};

FLY_VAR(Pool, cyclePool, 0x75438);
FLY_VAR(Ptr<Node>, cycles, 0x7544c);
FLY_VAR(i32, shipSpeed, 0x75498);  // along z, a second
FLY_VAR(Ptr<Node>, behaviours, 0x754b0);
FLY_VAR(Vec, gravity, 0x754b4);
FLY_VAR(Vec, showOffset, 0x7556c);  // from the camera
FLY_VAR(Pool, sightingPool, 0x75578);
FLY_VAR(u32, controlBits, 0x75ab4);  // what the player does with the mouse
FLY_VAR(Ptr<Behaviour>, lastEnemy, 0x75380);  // the first mission is won when it is gone
FLY_VAR(Ptr<Object>, aimedAt, 0x75388);       // what the enemies shoot at
FLY_VAR(u8, nextIsSilent, 0x76b54);           // the next explosion makes no sound

FLY_VAR(Object, cameraObject, 0xc0dc4);    // `camera` is its place in the world
FLY_VAR(Ptr<Camera>, theCamera, 0xc0e50);  // the behaviour of cameraObject
FLY_VAR(Vec, cameraStep, 0xc0e98);
FLY_VAR(i32, cameraYaw, 0xc0ea4);
FLY_VAR(i32, cameraRoll, 0xc0ea8);
FLY_VAR(i32, cameraPitch, 0xc0eac);
FLY_VAR(u8, cameraLevel, 0xc0f04);  // looks straight ahead: no rotation needed

// The original stores these too. Our code never reads them.
FLY_VAR(Ptr<Motion>, shipMotion, 0x75378);
FLY_VAR(Ptr<Collider>, shipCollider, 0x7537c);
FLY_VAR(u32, frameCount, 0x7538c);
FLY_VAR(bool, wentLeft, 0x75abe);  // at the last fork
FLY_VAR(Ptr<Track>, wayNotTaken, 0x75b8f);
FLY_VAR(i32, starNearest, 0xc039c);
FLY_VAR(i32, modelQuadCount, 0xd2b88);
FLY_VAR(i32, modelBrightness, 0xe1e6c);
FLY_VAR(u32, modelVariant, 0xe1e80);
FLY_VAR(i32, modelUnknown14, 0xe1e8c);
FLY_VAR(u8, modelMarked, 0xe1ecc);

// The three lists of objects.
FLY_VAR(Ptr<Node>, objects, 0xd7050);
FLY_VAR(Ptr<Node>, farObjects, 0xd7054);
FLY_VAR(Ptr<Node>, cameraSpaceObjects, 0xd2b70);
FLY_VAR(Ptr<Node>, sightings, 0xd2b48);
FLY_VAR(Ptr<Matrix>, objectMatrix, 0xd2b44);

struct Point {  // on screen
    i32 x, y;
};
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

struct ShortAngle {
    i16 x, y, z;
};
struct Spawn {  // something that waits in a piece of the canyon
    u16 kind;
    i16 x, y, z;  // from the piece's position
    ShortAngle angle;
};
static_assert(sizeof(Spawn) == 14);
struct SpawnKind {
    u32 flags;  // 1 model, 2 sprite
    Ptr<void> def;
    i32 unknown8;
    Fn start;  // makes it; may be 0
};
static_assert(sizeof(SpawnKind) == 16);
FLY_VAR(SpawnKind, spawnKinds, 0x79ba4);  // by Spawn::kind
inline const SpawnKind& kindOf(const Spawn* spawn) { return (&spawnKinds)[spawn->kind]; }
inline Vec positionOf(const Vec& piece, const Spawn* spawn) { return piece + Vec{spawn->x, spawn->y, spawn->z}; }

// The two lowest bits of Track::flags. The canyon parts at one kind of piece and comes together again at the other.
inline bool isFork(const Track* t) { return (t->flags & 3) == 1; }
inline bool isJoin(const Track* t) { return (t->flags & 3) == 3; }

#pragma pack(push, 1)
struct Asset {  // in lists of what a mission or a wave needs from disk. The first entry of a list says nothing
    enum : u8 { End = 0, Sprite = 4, Texture = 5, Model = 6 };
    u8 kind;
    Ptr<void> what;
    template <class T>
    T* as() const { return reinterpret_cast<T*>(what.get()); }
};
#pragma pack(pop)
static_assert(sizeof(Asset) == 5);

struct Picture {  // a full background, out of a .BKL file
    u16 w, h;
    Ptr<u8> pixels;
};

// The owner of a sprite that hangs far away, Saturn for one, and moves less than the ship does: drawAsDistantSprite().
struct FarObject : Behaviour {
    Vec place;
    i32 distance;  // 0x3c, it moves by 1 / distance of what the ship does
    i32 twiceDistance;
    i32 size;
    i32 sizeRatio;
};
static_assert(sizeof(FarObject) == 0x4c);

// The walls of a model that can be hit, a piece of the canyon for one: groups of planes, a 0 after the last. The kind
// of a group's first plane tells how many planes it has and how they combine: 1 to 4, that many planes and solid behind
// any of them; 5, 6, 7: two, three, four planes and solid behind all of them.
#pragma pack(push, 1)
struct WallPlane {
    u8 kind;
    union {
        i32 quad;  // until preparePlanes(): the number of the quad that has this normal and this d
        Vec normal;
    };
    i32 d;
};
#pragma pack(pop)
static_assert(sizeof(WallPlane) == 17);
struct BoundShape {
    Ptr<WallPlane> planes;
    Ptr<ModelDef> model;
};

// A box around an object, for collisions.
struct Box {
    i32 left, right, top, bottom, back, front;
};

// A place on the way of something that flies through the canyon.
struct Waypoint {
    Node node;
    u32 kind;
    Vec pos;
};
static_assert(sizeof(Waypoint) == 0x18);

FLY_VAR(Pool, colliderPool, 0x76a60);
FLY_VAR(Ptr<Node>, colliderLists, 0xe208c);  // the first of four
FLY_VAR(Pool, waypointPool, 0x7ade0);
FLY_VAR(SpriteDef, antibodySprite, 0x7b0c0);
FLY_VAR(SpriteDef, kamikazeSprite, 0x852bc);
FLY_VAR(SpriteDef, mantaSprite, 0x8697c);
FLY_VAR(SpriteDef, shieldSprite, 0x878b0);
FLY_VAR(SpriteDef, shipSprite, 0xb1850);
FLY_VAR(SpriteDef, laserSprite, 0xb1974);  // the shots of the ship
FLY_VAR(SpriteDef, explosionSprite, 0xb1f0c);
FLY_VAR(ModelDef, sparkModel, 0xb20f8);

}  // namespace fly

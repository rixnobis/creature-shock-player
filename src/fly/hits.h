// Colliders, shots and explosions: what only hits.cpp and shots.cpp look into.
#pragma once
#include "functions.h"

namespace fly {

// A local variable with an address in the game's memory: a function that is called by address gets its pointers as
// such addresses, and an ordinary local has none. The space lies above the heap and is used as a stack.
inline u32 localTop = 0xe80000;
template <class T>
class Local {
public:
    Local() : address(localTop) {
        localTop += (sizeof(T) + 15) & ~15u;
        memset(get(), 0, sizeof(T));
    }
    ~Local() { localTop = address; }
    Local(const Local&) = delete;
    Local& operator=(const Local&) = delete;
    T* get() const { return &at<T>(address); }
    T* operator->() const { return get(); }
    T& operator*() const { return *get(); }

private:
    u32 address;
};

// ---- Colliders ----

// Collider::flags. The four lists are 0..3; the bits given for list 0 are shifted by the number of the list.
enum : u32 {
    TakesDamage = 1,
    TakesPush = 2,
    GivesPush = 4,
    ForOwner = 8,             // the damage goes to the object's own collider; for a wall collider: the object bounces
    MeetsList = 0x10,         // looks for hits with that list
    MeetsGroup = 0x100,       // hits objects of that group (Object::flags, bits 14 and 15)
    HurtByList = 0x1000,      // that list does damage to it
    Damaged = 0x10000,        // results from here on
    Pushed = 0x20000,
    HitWall = 0x800000,
    TouchedList = 0x100000,
    DestroyedOfList = 0x1000000,  // it destroyed something of that list
    DestroyedByList = 0x10000000,
};

enum ShapeKind { Sphere, BoxShape, CylinderShape, Always };

// The end of a Collider's record that says what happened: the words at 0x24.
struct HitResult {
    Ptr<Object> other;
    Vec push;  // the direction of the hit, or the sum of all pushes for a collider that takes them
    i32 depth;
};
inline HitResult& resultOf(Collider* c) { return *reinterpret_cast<HitResult*>(c->unknown24); }

struct Box {
    i32 left, right, top, bottom, back, front;
};
struct Cylinder {
    u32 axis;    // 0 x, 1 y, 2 z
    i32 radius;  // below 0: a tube, one hits it from the inside
    i32 from, to;
};

// Two colliders that may touch, the one with the more complicated shape first.
struct Contact {
    struct Side {
        Ptr<Collider> collider;
        Ptr<Object> object;
        Vec at;
    } a, b;
    Vec offset;  // 0x28, from a to b
    Vec normal;  // 0x34, the same with length 1
    i32 depth;   // 0x40
};
static_assert(sizeof(Contact) == 0x44);

// The walls of a piece of the canyon: groups of planes, a 0 after the last. The kind of a group's first plane tells
// how many planes it has and how they combine: 1 to 4, that many planes and solid behind any of them; 5, 6, 7: two,
// three, four planes and solid behind all of them.
struct [[gnu::packed]] WallPlane {
    u8 kind;
    Vec normal;
    i32 d;
};
static_assert(sizeof(WallPlane) == 17);

struct WallHit {
    Vec normal;
    i32 depth;
    i32 speed;  // of the object along the normal, below 0 towards the wall
};

// ---- Shots and explosions ----

struct Projectile {
    union {
        Ptr<SpriteDef> sprite;
        Ptr<ModelDef> model;
    };
    i32 life;
};

struct Weapon {
    enum : u8 { AtShip = 1, NoSpeed = 2, Straight = 4 };
    union {
        u32 flags;
        u8 flagBytes[4];
    };
    Vec muzzle;  // relative to the shooter
    Vec angle;
    i32 speed;
    i32 unknown20;
    i32 spread;
    Fn make;  // makeSpriteShot, makeModelShot ...
    Ptr<Projectile> projectile;
};
static_assert(sizeof(Weapon) == 0x30);

struct Shot : Behaviour {
    Ptr<Object> shooter;
    Ptr<Track> track;     // 0x34, the piece of the canyon it is in
    Ptr<Collider> walls;  // 0x38, its collider for the walls, if it has one
};
static_assert(sizeof(Shot) == 0x3c);

// One line of the script of a big explosion.
struct Blast {
    enum : u8 { End, Attached, Drifting, Spark, Hide };
    enum : u8 { ScaledPlace = 1, ScaledSize = 2 };  // in proportion to the size of what explodes
    i32 time;                                       // since the start, below 0 at the end of the script
    u8 kind;
    u8 options;
    u16 unknown6;
    Vec at;
    i32 size;
    Vec angle;
};
static_assert(sizeof(Blast) == 0x24);

struct Wreck : Behaviour {  // unknown18 counts the explosions that are still to be seen
    Ptr<Object> body;
    Ptr<Blast> next;
};
static_assert(sizeof(Wreck) == 0x38);

struct [[gnu::packed]] Asset {  // of the list of what a stage needs
    enum : u8 { Sprite = 4, Texture = 5, Model = 6 };
    u8 kind;
    u32 def;
};
static_assert(sizeof(Asset) == 5);

}  // namespace fly

// The enemies: what both missions' files share, and the records of the first mission's second half.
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

namespace foetools {

// A box around the origin of its object: what a collider of kind 1 is tested with.
struct Box {
    i32 left, right, top, bottom, front, back;
};

// A gun of the program's tables: 0x3d484 fires it.
struct Gun {
    u32 flags;
    Vec muzzle;
    Vec angle;
    i32 speed;
    i32 interval;
    i32 spread;
    Fn shot;
    Ptr<void> shotData;
};
static_assert(sizeof(Gun) == 0x30);

// A way of overriding the ship's speed for a while, in the ship's behaviour at 0x40: the speed factor goes from
// `factor` to `target`, stays there, and comes back to `normal`. 0x2000 = 1.
struct Throttle {
    u32 flags;  // 1 on, 6 phase, 0x40 also pulls the ship to the middle
    i32 target;
    i32 factor;
    i32 normal;
    i32 slowdown, recovery;  // change a second
    i32 hold;                // time at the target
    i32 until;
};

// Bits of flagBytes[2] and [3] of a collider.
constexpr u8 AnyHit = 0xf0;
constexpr u8 Touched = 0x10;
constexpr u8 AnimationEnded = 0x10;  // in flagBytes[1] of a motion
constexpr u8 HitFlash = 2;           // in flagBytes[3] of an object: drawn bright for one frame

constexpr u32 SpriteFlags = 0x5000;
constexpr u32 ModelFlags = 0x105002;
constexpr Fn DrawSprite{0x2c4e9};
constexpr Fn DrawModel{0x2d39e};

FLY_VAR(Ptr<Node>, scene, 0xd7050);        // the objects that are not part of another
FLY_VAR(Ptr<Node>, backScene, 0xd7054);    // those behind them
FLY_VAR(Ptr<Node>, behaviours, 0x754b0);   // everything that moves by itself
FLY_VAR(Ptr<Matrix>, objectMatrix, 0xd2b44);  // of the object at hand

inline i32 min(i32 a, i32 b) { return a < b ? a : b; }
inline i32 magnitude(i32 v) { return v < 0 ? -v : v; }
inline i32 limit(i32 v, i32 low, i32 high) { return v < low ? low : v > high ? high : v; }

// 0 to n - 1, of the C library's numbers
inline i32 randomBelow(i32 n) { return ((random() & 0xfff) * n) >> 12; }
// The same from the table of random numbers the missions keep, so that they play out alike.
inline i32 tableRandom(i32 n) { return call<i32>(Fn{0x24f58}, Ptr<u32>::at(0x7adf4), n); }

inline bool isPast(i32 time) { return now - time >= 0; }
// Distance in front of the ship's camera.
inline i32 ahead(const Object* o) { return o->world.z - camera.z; }
inline bool isBehind(const Object* o) { return o->world.z <= camera.z; }
inline bool isGone(const Behaviour* b) { return b->flags & 1; }
// SpriteDef and ModelDef keep the radius at the same place.
inline i32 radiusOf(const Object* o) { return o->anim.model->radius; }

inline void setName(char (&name)[8], u32 text) { memcpy(name, mem + text, strnlen(&at<char>(text), 7)); }

inline Ptr<Object> takeObject() { return call<Object*>(Fn{0x2a809}); }
inline void giveObjectBack(Object* o) { call(Fn{0x2a83b}, o); }

template <class T>
T* newFoe(Fn step, u32 name, u32 state = 0) {
    T* b = call<T*>(Fn{0x2677f}, step, u32(sizeof(T)), state);
    setName(b->name, name);
    return b;
}

inline void connect(Behaviour* b, Object* o) {
    b->object = o;
    o->behaviour = b;
}

inline void playSequence(Object* o, i32 sequence) { call(Fn{0x249ca}, &o->anim, sequence); }
inline bool sequenceEnds(Object* o) { return call<i32>(Fn{0x24811}, &o->anim) == 1; }

inline void wearSprite(Object* o, SpriteDef* def) {
    o->flags = SpriteFlags;
    o->draw = DrawSprite;
    o->anim.def = def;
    call(Fn{0x2474a}, &o->anim);
}

inline Matrix* matrixOf(Object* o) {
    objectMatrix = call<Matrix*>(Fn{0x2816d}, o);
    return objectMatrix;
}
inline void turnBy(const Vec* in, Vec* out, const Matrix* m) { call(Fn{0x29669}, in, out, m); }
inline void makeRotation(i32 roll, i32 pitch, i32 yaw, Matrix* out) { call(Fn{0x28a08}, roll, pitch, yaw, out); }
inline i32 rootOf(i32 v) { return call<i32>(Fn{0x23f22}, v); }
inline i32 lengthOf(const Vec& v) { return rootOf(v.x * v.x + v.y * v.y + v.z * v.z); }
inline i32 angleOf(i32 across, i32 along) { return call<i32>(Fn{0x28038}, across, along); }
inline Vec scaled(const Vec& v, i32 by) { return {(v.x * by) >> 15, (v.y * by) >> 15, (v.z * by) >> 15}; }
inline Vec operator+(const Vec& a, const Vec& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator-(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

inline Ptr<Collider> takeCollider(Object* o, u32 flags, Box* box = nullptr) {
    return call<Collider*>(Fn{0x3b6b7}, o, flags, box ? 1 : 0, (o->flags & 0x3000) >> 12, box);
}
inline Ptr<Collider> giveCollider(Object* o, u32 flags, i32 health, i32 damage, Box* box = nullptr) {
    Ptr<Collider> c = takeCollider(o, flags, box);
    o->colliders = c;
    c->health = health;
    c->damage = damage;
    return c;
}
inline void freeCollider(Ptr<Collider>* c) { call(Fn{0x3b827}, c); }
inline void clearHits(Collider* c) { c->flagBytes[2] = c->flagBytes[3] = 0; }
inline bool isHit(const Collider* c) { return c->flagBytes[2] & AnyHit; }
inline bool isDestroyed(const Collider* c) { return c->flagBytes[3] & AnyHit; }

// Marks the behaviour and its parts to be removed on the next frame.
inline void finish(Behaviour* b) { call(Fn{0x268a1}, b); }
// Explosions of the first and of the second mission, in the place of an object.
inline void burst(Behaviour* b) { call(Fn{0x3dbaf}, b); }
inline void burstInCanyon(Behaviour* b) { call(Fn{0x3dd5d}, b); }
inline void shootWith(Behaviour* b, Gun* gun) { call(Fn{0x3d484}, b, gun); }
inline void stepParts(Behaviour* b) { call(Fn{0x2681c}, b->children); }

inline void addToScene(Object* o) { link(&scene, &o->node); }
inline void addBehaviour(Behaviour* b) { link(&behaviours, &b->node); }
// Makes b, with its object, a part of another.
inline void attach(Behaviour* b, Behaviour* to) {
    link(&to->object->children, &b->object->node);
    b->object->parent = to->object;
    link(reinterpret_cast<Ptr<Node>*>(&to->children), &b->node);
}

inline Ptr<Throttle> throttleOfPlayer() { return Ptr<Throttle>::at(player.a + 0x40); }

// Shows the pictures one after the other on a texture.
inline void cyclePictures(Ptr<TextureSet>* pictures, Ptr<TextureSet>* target, i32 count) {
    call(Fn{0x242b4}, 1, pictures, target, count);
}

}  // namespace foetools

// ---- First mission ----

// A strand of a net, stretched between two of its knots.
struct Net : Behaviour {
    i32 unknown30[3];
    i32 strands;    // 0x3c
    i32 connected;  // 0x40, how many strands reach their other end
};
struct Strand : Behaviour {
    Ptr<Net> net;
    Ptr<Behaviour> from, to;  // 0x34
    i32 distance;             // 0x3c, between the two knots
    i32 reach;                // 0x40
};
static_assert(sizeof(Strand) == 0x44);

struct Iris : Behaviour {
    i32 brakeDistance;
};

struct Starfish : Behaviour {
    i32 speed;  // 0x30
    i32 rest;   // 0x34, time between two attacks
};

struct Jellyfish : Behaviour {
    i32 interval;           // 0x30, between two rows of its mines
    i32 gap;                // 0x34, between two mines
    Ptr<Behaviour> mines[6];  // 0x38, of the row before
    i32 first, last;        // 0x50, the part of `mines` in use
};
static_assert(sizeof(Jellyfish) == 0x58);

struct JellyMine : Behaviour {
    Ptr<Behaviour> neighbours[2];  // the web is spun to these
    i32 gap;
};

struct JellyWeb : Behaviour {
    Ptr<Behaviour> mine, other;
};

struct Boss : Behaviour {
    Ptr<Collider> gunColliders[2];  // 0x30, left and right
    i32 distance;                   // 0x38, it keeps from the ship
};

// One of the five openings the boss lets smaller enemies out of.
struct BossGateDef {
    enum Kind : u32 { MantaRay, Antibody, Kamikaze } kind;
    u32 most;  // alive at a time
    i32 firstDelay, delay;
    Vec pos, angle;
};
static_assert(sizeof(BossGateDef) == 0x28);
struct BossGate : Behaviour {
    Ptr<BossGateDef> def;  // 0x30
    Ptr<Boss> boss;        // 0x34
    i32 alive;             // 0x38
    i32 size, fullSize;    // 0x3c
};
static_assert(sizeof(BossGate) == 0x44);

}  // namespace fly

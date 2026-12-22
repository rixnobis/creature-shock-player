// The enemies: what both missions' files share, and the records of the first mission's second half.
#pragma once
#include "foes1a.h"

namespace fly {

namespace foetools {

using Gun = Weapon;

// Bits of flagBytes[2] and [3] of a collider.
constexpr u8 AnyHit = 0xf0;
constexpr u8 Touched = 0x10;

constexpr u8 HitFlash = 2;           // in flagBytes[3] of an object: drawn bright for one frame

constexpr u32 SpriteFlags = 0x5000;
constexpr u32 ModelFlags = 0x105002;
constexpr Fn DrawSprite = address::drawAsSprite, DrawModel = address::drawAsModel;


inline i32 min(i32 a, i32 b) { return a < b ? a : b; }
inline i32 magnitude(i32 v) { return v < 0 ? -v : v; }
inline i32 limit(i32 v, i32 low, i32 high) { return v < low ? low : v > high ? high : v; }

// 0 to n - 1, of the C library's numbers
inline i32 randomBelow(i32 n) { return ((random() & 0xfff) * n) >> 12; }
// The same from the table of random numbers the missions keep, so that they play out alike.
inline i32 tableRandom(i32 n) { return noise(Ptr<u32>::at(0x7adf4), n); }

inline bool isPast(i32 time) { return now - time >= 0; }
// Distance in front of the ship's camera.
inline i32 ahead(const Object* o) { return o->world.z - camera.z; }
inline bool isBehind(const Object* o) { return o->world.z <= camera.z; }
inline bool isGone(const Behaviour* b) { return b->flags & 1; }
// SpriteDef and ModelDef keep the radius at the same place.
inline i32 radiusOf(const Object* o) { return o->anim.model->radius; }

inline void setName(char (&name)[8], u32 text) { memcpy(name, mem + text, strnlen(&at<char>(text), 7)); }

inline Ptr<Object> takeObject() { return newObject(); }
inline void giveObjectBack(Object* o) { removeObject(o); }

template <class T>
T* newFoe(Fn step, u32 name, u32 state = 0) {
    T* b = static_cast<T*>(newBehaviour(step, u32(sizeof(T)), state));
    setName(b->name, name);
    return b;
}

inline void connect(Behaviour* b, Object* o) {
    b->object = o;
    o->behaviour = b;
}

inline void playSequence(Object* o, i32 sequence) { startSequence(&o->anim, sequence); }
inline bool sequenceEnds(Object* o) { return stepAnimation(&o->anim) == 1; }

inline void wearSprite(Object* o, SpriteDef* def) {
    o->flags = SpriteFlags;
    o->draw = DrawSprite;
    o->anim.def = def;
    startAnimation(&o->anim);
}

inline Matrix* matrixOf(Object* o) {
    objectMatrix = worldMatrix(o);
    return objectMatrix;
}
inline void turnBy(const Vec* in, Vec* out, const Matrix* m) { turn(in, out, m); }
inline void makeRotation(i32 roll, i32 pitch, i32 yaw, Matrix* out) { matrixFromAngles(roll, pitch, yaw, out); }
inline i32 rootOf(i32 v) { return squareRoot(v); }
inline i32 lengthOf(const Vec& v) { return rootOf(v.x * v.x + v.y * v.y + v.z * v.z); }
inline i32 angleOf(i32 across, i32 along) { return arcTangent(across, along); }
inline Vec scaled(const Vec& v, i32 by) { return {(v.x * by) >> 15, (v.y * by) >> 15, (v.z * by) >> 15}; }
inline Vec operator+(const Vec& a, const Vec& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator-(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

inline Ptr<Collider> takeCollider(Object* o, u32 flags, Box* box = nullptr) {
    return addCollider(o, flags, box ? 1 : 0, (o->flags & 0x3000) >> 12, box);
}
inline Ptr<Collider> giveCollider(Object* o, u32 flags, i32 health, i32 damage, Box* box = nullptr) {
    Ptr<Collider> c = takeCollider(o, flags, box);
    o->colliders = c;
    c->health = health;
    c->damage = damage;
    return c;
}
inline void freeCollider(Ptr<Collider>* c) { dropCollider(c); }
inline void clearHits(Collider* c) { c->flagBytes[2] = c->flagBytes[3] = 0; }
inline bool isHit(const Collider* c) { return c->flagBytes[2] & AnyHit; }
inline bool isDestroyed(const Collider* c) { return c->flagBytes[3] & AnyHit; }

// Marks the behaviour and its parts to be removed on the next frame.
inline void finish(Behaviour* b) { startDying(b); }
// Explosions of the first and of the second mission, in the place of an object.
inline void burst(Behaviour* b) { explodeDrifting(b); }
inline void burstInCanyon(Behaviour* b) { explode(b); }
inline void shootWith(Behaviour* b, Gun* gun) { fire(b, gun); }
inline void stepParts(Behaviour* b) { runBehaviours(b->children); }

inline void addToScene(Object* o) { link(&objects, &o->node); }
inline void addBehaviour(Behaviour* b) { link(&behaviours, &b->node); }
// Makes b, with its object, a part of another.
inline void attach(Behaviour* b, Behaviour* to) {
    link(&to->object->children, &b->object->node);
    b->object->parent = to->object;
    link(reinterpret_cast<Ptr<Node>*>(&to->children), &b->node);
}

inline Throttle* throttleOfPlayer() { return &static_cast<Player*>(player.get())->throttle; }

// Shows the pictures one after the other on a texture.
inline void cyclePictures(Ptr<TextureSet>* pictures, Ptr<TextureSet>* target, i32 count) {
    startCycle(1, &pictures->a, &target->a, count);
}

}  // namespace foetools

// ---- First mission ----

// A strand of a net, stretched between two of its knots.
struct Strand : Behaviour {
    Ptr<foes1a::Fishnet> net;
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

// Helpers for foes1a.cpp and fishnet.cpp: making a behaviour with its object, and reading what has hit it.
#pragma once
#include <algorithm>

#include "foes1a.h"

namespace fly::foes1a {

FLY_VAR(Ptr<Node>, scene, 0xd7050);          // the objects that are not part of another
FLY_VAR(Ptr<Node>, backScene, 0xd7054);      // those behind them
FLY_VAR(Ptr<Node>, behaviours, 0x754b0);     // everything that moves by itself
FLY_VAR(Ptr<Matrix>, objectMatrix, 0xd2b44);  // of the object at hand
FLY_VAR(Vec, origin, 0x754e4);
FLY_VAR(Vec, noRotation, 0x754f0);
FLY_VAR(Vec, towardsShip, 0x75508);  // half a turn: what flies this way comes at the ship

constexpr Fn DrawSprite{0x2c4e9};
constexpr u32 EnemyObject = 0x5000;    // Object::flags; the kind of its colliders is in 0x3000
constexpr u32 AnimationEnded = 0x1000;  // Motion::flags

inline i32 clamp(i32 v, i32 low, i32 high) { return v < low ? low : v > high ? high : v; }
inline i32 distanceOf(i32 v) { return v < 0 ? -v : v; }
inline i32 smallAngle(i32 angle) { return i16(angle); }  // -0x8000 to 0x7fff

// 0 to n - 1, from the table of random numbers the missions keep, so that they play out alike.
inline i32 tableRandom(i32 n) { return call<i32>(Fn{0x24f58}, &at<u32>(0x7adf4), n); }
// The same from the C library's numbers.
inline i32 randomBelow(i32 n) { return ((random() & 0xfff) * n) >> 12; }

inline bool isPast(i32 time) { return now - time >= 0; }
inline i32 ahead(const Object* o) { return o->world.z - camera.z; }  // how far in front of the camera

// New behaviour of class T and its object, linked to each other.
template <class T>
T* create(Fn step, u32 name, u32 objectFlags) {
    T* b = call<T*>(Fn{0x2677f}, step, u32(sizeof(T)), 0);
    Ptr<Object> o = call<Object*>(Fn{0x2a809});
    const char* text = &at<char>(name);
    memcpy(b->name, text, strnlen(text, 7));
    memcpy(o->name, text, strnlen(text, 7));
    b->object = o;
    o->behaviour = b;
    o->flags = objectFlags;
    return b;
}

inline void showSprite(Object* o, SpriteDef* sprite, Fn draw = DrawSprite) {
    o->anim.def = sprite;
    call(Fn{0x2474a}, &o->anim);
    o->draw = draw;
    call(Fn{0x2a996}, o);
}
inline void playSequence(Object* o, i32 sequence) { call(Fn{0x249ca}, &o->anim, sequence); }

inline Matrix* matrixOf(Object* o) {
    objectMatrix = call<Matrix*>(Fn{0x2816d}, o);
    return objectMatrix;
}

inline Ptr<Collider> newCollider(Object* o, u32 flags, u32 list, void* shape = nullptr) {
    return call<Collider*>(Fn{0x3b6b7}, o, flags, 0, list, shape);
}
inline Ptr<Collider> giveCollider(Object* o, u32 flags) {
    o->colliders = newCollider(o, flags, (o->flags & 0x3000) >> 12);
    return o->colliders;
}
inline void dropCollider(Ptr<Collider>* c) { call(Fn{0x3b827}, c); }

inline bool isTouched(const Collider* c) { return c->flagBytes[2] & 0x10; }
inline bool isHit(const Collider* c) { return c->flagBytes[2] & 0xf0; }
inline bool isDestroyed(const Collider* c) { return c->flagBytes[3] & 0xf0; }
inline void forgetHit(Collider* c) { c->flagBytes[2] &= 0xf; }
inline void flash(Object* o) { o->flagBytes[3] |= 2; }  // drawn bright for a frame

inline void explode(Behaviour* b) { call(Fn{0x3dbaf}, b, 0); }
inline void die(Behaviour* b) { call(Fn{0x268a1}, b); }  // b and its children go on the next frame
inline void fire(Behaviour* b, Gun* gun) { call(Fn{0x3d484}, b, gun); }

inline void addToWorld(Behaviour* b) {
    link(&scene, &b->object->node);
    link(&behaviours, &b->node);
}

inline Behaviour* nextOf(const Behaviour* b) { return reinterpret_cast<Behaviour*>(b->node.next.get()); }
inline void stepChildren(Behaviour* b) { call(Fn{0x2681c}, b->children); }
inline void addChild(Behaviour* parent, Behaviour* b) {
    link(&parent->object->children, &b->object->node);
    b->object->parent = parent->object;
    link(reinterpret_cast<Ptr<Node>*>(&parent->children), &b->node);
}
// The children outlive their parent.
inline void releaseChildren(Behaviour* parent) {
    for (Behaviour *b = parent->children, *next; b; b = next) {
        next = nextOf(b);
        unlink(&b->node);
        link(&behaviours, &b->node);
    }
}

// Whether b has been sent this signal; it is answered only once.
inline bool receive(Behaviour* b, Signal signal) {
    if (!(b->flags & signal)) return false;
    b->flags &= ~signal;
    return true;
}

inline void startHoming(Homing* h, Vec* goal) { call(Fn{0x26b86}, h, goal); }
inline void home(Object* o, Homing* h, const Vec& goal, Steering* steering) {
    h->goal = goal;
    call(Fn{0x26bd7}, o, h, steering);
}

}  // namespace fly::foes1a

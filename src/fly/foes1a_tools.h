// Helpers for foes1a.cpp and fishnet.cpp: making a behaviour with its object, and reading what has hit it.
#pragma once
#include <algorithm>

#include "foes1a.h"

namespace fly::foes1a {

FLY_VAR(Vec, origin, 0x754e4);
FLY_VAR(Vec, noRotation, 0x754f0);
FLY_VAR(Vec, towardsShip, 0x75508);  // half a turn: what flies this way comes at the ship

constexpr Fn DrawSprite = address::drawAsSprite;
constexpr u32 EnemyObject = 0x5000;    // Object::flags; 0x3000 is the number of its list of colliders

inline i32 clamp(i32 v, i32 low, i32 high) { return v < low ? low : v > high ? high : v; }
inline i32 distanceOf(i32 v) { return v < 0 ? -v : v; }
inline i32 smallAngle(i32 angle) { return i16(angle); }  // -0x8000 to 0x7fff

// 0 to n - 1, from the table of random numbers the missions keep, so that they play out alike.
inline i32 tableRandom(i32 n) { return noise(&at<u32>(0x7adf4), n); }
// The same from the C library's numbers.
inline i32 randomBelow(i32 n) { return ((random() & 0xfff) * n) >> 12; }

inline bool isPast(i32 time) { return now - time >= 0; }
inline i32 ahead(const Object* o) { return o->world.z - camera.z; }  // how far in front of the camera

// New behaviour of class T and its object, linked to each other.
template <class T>
T* create(Fn step, u32 name, u32 objectFlags) {
    T* b = static_cast<T*>(newBehaviour(step, u32(sizeof(T)), 0));
    Ptr<Object> o = newObject();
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
    startAnimation(&o->anim);
    o->draw = draw;
    setNaturalSize(o);
}
inline void playSequence(Object* o, i32 sequence) { startSequence(&o->anim, sequence); }

inline Matrix* matrixOf(Object* o) {
    objectMatrix = worldMatrix(o);
    return objectMatrix;
}

inline Ptr<Collider> newCollider(Object* o, u32 flags, u32 list, void* shape = nullptr) {
    return addCollider(o, flags, 0, list, shape);
}
inline Ptr<Collider> giveCollider(Object* o, u32 flags) {
    o->colliders = newCollider(o, flags, (o->flags & 0x3000) >> 12);
    return o->colliders;
}

inline bool isTouched(const Collider* c) { return c->flagBytes[2] & 0x10; }
inline bool isHit(const Collider* c) { return c->flagBytes[2] & 0xf0; }
inline bool isDestroyed(const Collider* c) { return c->flagBytes[3] & 0xf0; }
inline void forgetHit(Collider* c) { c->flagBytes[2] &= 0xf; }
inline void flash(Object* o) { o->flagBytes[3] |= 2; }  // drawn bright for a frame

inline void burst(Behaviour* b) { explodeDrifting(b); }

inline void addToWorld(Behaviour* b) {
    link(&objects, &b->object->node);
    link(&behaviours, &b->node);
}

inline Behaviour* nextOf(const Behaviour* b) { return reinterpret_cast<Behaviour*>(b->node.next.get()); }
inline void stepChildren(Behaviour* b) { runBehaviours(b->children); }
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

inline void startHoming(Target* h, Vec* goal) { setTarget(h, goal); }
inline void home(Object* o, Target* h, const Vec& goal, Steering* steering) {
    h->at = goal;
    steerTo(o, h, steering);
}

}  // namespace fly::foes1a

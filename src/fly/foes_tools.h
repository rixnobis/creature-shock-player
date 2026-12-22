// What the files of the enemies share: making an enemy with its object, its colliders and what has hit it, and random
// numbers.
#pragma once
#include "hits.h"
#include "pilot.h"

namespace fly {

using Gun = Weapon;

// What behaviours tell each other: bits of Behaviour::flags. The receiver clears them.
enum Signal : u32 {
    Go = 0x100,          // a manta's gun: drop; a manta: turn away; a net: arrange the men; a man, a strand or a gate of
                         // the boss: begin
    Leave = 0x200,       // a manta's gun: its manta is gone; a strand: let go; a man: a strand has arrived
    StrandTorn = 0x400,  // a man: one of his strands has been shot or stretched too far
};

FLY_VAR(Vec, noRotation, 0x754f0);

constexpr Fn DrawSprite = address::drawAsSprite, DrawModel = address::drawAsModel;

inline i32 clamp(i32 v, i32 low, i32 high) { return v < low ? low : v > high ? high : v; }
inline i32 lengthOf(const Vec& v) { return squareRoot(dot(v, v)); }
inline Vec scaled(const Vec& v, i32 by) { return {(v.x * by) >> 15, (v.y * by) >> 15, (v.z * by) >> 15}; }

// 0 to n - 1, from the C library's numbers.
inline i32 randomBelow(i32 n) { return ((random() & 0xfff) * n) >> 12; }
// The same from the table of random numbers the missions keep, so that they play out alike.
inline i32 tableRandom(i32 n) { return noise(&at<u32>(0x7adf4), n); }

inline bool isPast(i32 time) { return now - time >= 0; }
inline i32 ahead(const Object* o) { return o->world.z - camera.z; }  // how far in front of the camera
inline bool isBehind(const Object* o) { return o->world.z <= camera.z; }
inline bool isGone(const Behaviour* b) { return b->flags & 1; }
// Sprites and models have their radius at the same place.
inline i32 radiusOf(const Object* o) { return o->anim.def->radius; }

// ---- Making one ----

// The names of enemies are cut off after seven letters.
inline void setName(char* name, u32 text) { setName(name, text, u32(strnlen(&at<char>(text), 7))); }

template <class T>
T* namedBehaviour(Fn step, u32 name, u32 state = 0) {
    T* b = static_cast<T*>(newBehaviour(step, u32(sizeof(T)), state));
    setName(b->name, name);
    return b;
}

// A behaviour of class T and its object. `flags` are those of the object.
template <class T>
T* newFoe(Fn step, u32 name, u32 flags = EnemyObject) {
    T* b = namedBehaviour<T>(step, name);
    Ptr<Object> o = newObject();
    setName(o->name, name);
    connect(b, o);
    o->flags = flags;
    return b;
}

inline void wearSprite(Object* o, SpriteDef* sprite, Fn draw = DrawSprite) {
    o->anim.def = sprite;
    startAnimation(&o->anim);
    o->draw = draw;
}

template <class T>
T* newSpriteFoe(Fn step, u32 name, SpriteDef* sprite, u32 flags = EnemyObject, Fn draw = DrawSprite) {
    T* b = newFoe<T>(step, name, flags);
    wearSprite(b->object, sprite, draw);
    setNaturalSize(b->object);
    return b;
}

inline void playSequence(Object* o, i32 sequence) { startSequence(&o->anim, sequence); }
inline bool sequenceEnds(Object* o) { return stepAnimation(&o->anim) == 1; }

inline Matrix* matrixOf(Object* o) {
    objectMatrix = worldMatrix(o);
    return objectMatrix;
}

inline void addToScene(Object* o) { link(&objects, &o->node); }
inline void addBehaviour(Behaviour* b) { link(&behaviours, &b->node); }
inline Behaviour* addToWorld(Behaviour* b) {
    addToScene(b->object);
    addBehaviour(b);
    return b;
}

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
        addBehaviour(b);
    }
}

// Whether b has been sent this signal; it is answered only once.
inline bool receive(Behaviour* b, Signal signal) {
    if (!(b->flags & signal)) return false;
    b->flags &= ~signal;
    return true;
}

// ---- Hits ----

// A collider in the list that the object's flags name.
inline Ptr<Collider> takeCollider(Object* o, u32 flags, Box* box = nullptr) {
    return addCollider(o, flags, box ? BoxShape : Sphere, (o->flags & 0x3000) >> 12, box);
}
// The one that goes with the object.
inline Ptr<Collider> giveCollider(Object* o, u32 flags) {
    o->colliders = takeCollider(o, flags);
    return o->colliders;
}
inline Ptr<Collider> giveCollider(Object* o, u32 flags, i32 health, i32 damage, Box* box = nullptr) {
    Ptr<Collider> c = takeCollider(o, flags, box);
    o->colliders = c;
    c->health = health;
    c->damage = damage;
    return c;
}

inline bool isTouched(const Collider* c) { return c->flagBytes[2] & 0x10; }  // by the ship or its shots
inline bool isHit(const Collider* c) { return c->flagBytes[2] & 0xf0; }
inline bool isDestroyed(const Collider* c) { return c->flagBytes[3] & 0xf0; }
inline void forgetHit(Collider* c) { c->flagBytes[2] &= 0xf; }
inline void clearHits(Collider* c) { c->flagBytes[2] = c->flagBytes[3] = 0; }

inline void flash(Object* o) { o->flagBytes[3] |= 2; }  // drawn bright for a frame
// For a shot that does not destroy the enemy.
inline void flashIfHit(Object* o, Collider* c) {
    if (!isHit(c)) return;
    forgetHit(c);
    flash(o);
}

// ---- Other things ----

inline Throttle* throttleOfPlayer() { return &static_cast<Player*>(player.get())->throttle; }

// Shows the pictures one after the other on a texture.
inline void cyclePictures(Ptr<TextureSet>* pictures, Ptr<TextureSet>* target, i32 count) {
    startCycle(1, &pictures->a, &target->a, count);
}

}  // namespace fly

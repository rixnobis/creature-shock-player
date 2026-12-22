// The display of the ship's shield, and the list of what is drawn on top of the picture.
#include "pilot.h"

#include <algorithm>

namespace fly {

namespace {

constexpr Fn StepShieldDisplay{0x3b4e3};
constexpr Fn DrawFixedSprite{0x2ca87};
constexpr i32 FullShield = 0x2000;
constexpr i32 ShieldPerLevel = 0x333;
constexpr i32 Levels = 10;
constexpr i32 RechargeTime = 0x8000;

FLY_VAR(SpriteDef, shieldSprite, 0x878b0);
FLY_VAR(const Vec, shieldPosition, 0x76a54);
FLY_VAR(i32, rechargeDifficulty, 0x76a18);
FLY_VAR(i32, rechargeStage, 0x75320);
using RechargeTable = i32[2][4];  // stage, difficulty
FLY_VAR(const RechargeTable, recharge, 0x76a1c);

using ColliderLists = Ptr<Node>[4];
FLY_VAR(ColliderLists, colliderLists, 0xe208c);

}  // namespace

void resetOverlay() {
    overlay = nullptr;
    resetPool(&overlayPool);
}

OverlayEntry* addToOverlay(Object* o) {
    OverlayEntry* e = reinterpret_cast<OverlayEntry*>(take(&overlayPool, false));
    if (e) {
        e->object = o;
        link(&overlay, &e->node);
    }
    return e;
}

void drawOverlay(OverlayEntry* first) {
    for (OverlayEntry* e = first; e; e = reinterpret_cast<OverlayEntry*>(e->node.next.get()))
        call(e->object->draw, e->object, &e->object->world);
}

ShieldDisplay* showShield(Player* p) {
    ShieldDisplay* d = makeShieldDisplay(p->object->colliders);
    link(&behaviours, &d->node);
    return d;
}

ShieldDisplay* makeShieldDisplay(Collider* shield) {
    ShieldDisplay* d = call<ShieldDisplay*>(Fn{0x2677f}, StepShieldDisplay, u32(sizeof(ShieldDisplay)), 0);
    setName(d->name, 0x7179c);
    d->shield = shield;
    d->level = 0;

    Object* o = call<Object*>(Fn{0x2a809});
    setName(o->name, 0x7179c);
    d->object = o;
    o->behaviour = d;
    o->flags = 0x10002000;
    o->draw = DrawFixedSprite;
    o->anim.def = &shieldSprite;
    call(Fn{0x2474a}, &o->anim);
    call(Fn{0x2a996}, o);
    o->pos = shieldPosition;
    o->world = o->pos;
    giveMotion(o, 0x400);

    d->time = now + RechargeTime;
    addToOverlay(o);
    link(&cameraSpaceObjects, &o->node);
    return d;
}

// The shield recharges once a second. The display follows it one level at a time, each with its animation:
// sequences 0 to 9 on the way up, 10 to 19 on the way down.
void stepShieldDisplay(ShieldDisplay* d) {
    Object* o = d->object;
    i32& health = d->shield->health;

    if (now - d->time >= 0) {
        health += recharge[rechargeStage][rechargeDifficulty];
        d->time = now + RechargeTime;
    }
    health = std::clamp(health, 0, FullShield);

    if ((d->state & 0xff) == ShieldDisplay::Animating) {
        constexpr u8 Ended = 0x10;
        if (!(o->motion->flagBytes[1] & Ended)) return;
        o->motion->flagBytes[1] &= ~Ended;
        d->state = ShieldDisplay::Still;
    }
    if ((d->state & 0xff) != ShieldDisplay::Still) return;

    auto play = [&](i32 sequence) {
        call(Fn{0x249ca}, &o->anim, sequence);
        d->state = ShieldDisplay::Animating;
    };
    i32 level = health / ShieldPerLevel;
    if (d->level < level && d->level < Levels - 1) {
        d->level++;
        play(d->level);
    } else if (d->level > level && d->level > 0) {
        d->level--;
        play(d->level + Levels);
    }
}

void resetColliders() {
    for (Ptr<Node>& list : colliderLists) list = nullptr;
    resetPool(&colliderPool);
}

}  // namespace fly

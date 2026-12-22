// The first mission's backdrop and its simpler enemies: asteroids, kamikazes, mine layers, mantas and antibodies. Also
// the player's missiles, which both missions use. The fishermen are in fishnet.cpp.
//
// An enemy has an add function, which the mission's script calls, and a step function for every frame. The addRandom
// functions put one somewhere ahead of the ship when the script leaves the place open.
#include "foes1a_tools.h"

namespace fly {

using namespace foes1a;

// ---- The player's missiles ----

constexpr i32 MissileLife = 0x8000;

Behaviour* fireMissile(Behaviour* shooter) { return launchMissile(shooter, &at<Vec>(0x2fee4)); }

Behaviour* launchMissile(Behaviour* shooter, Vec* muzzle) {
    playEffect(4);  // its sound
    Missile* m = create<Missile>(address::stepMissile, 0x7169b, 0x8000);
    Object* o = m->object;
    m->shooter = shooter->object;
    m->time = now + MissileLife;
    showSprite(o, &at<SpriteDef>(0xb1974));

    // The muzzle is not turned with the ship: the original does turn it, but then uses the unturned one.
    Matrix* direction = matrixOf(shooter->object);
    o->pos.x = shooter->object->world.x + muzzle->x;
    o->pos.y = shooter->object->world.y + muzzle->y;
    o->pos.z = shooter->object->world.z + muzzle->z;
    Ptr<Motion> motion = giveMotion(o, 0x44a);
    motion->speed.z = stage == 0 ? 0xe100 : 0x9600;
    turn(&motion->speed, &motion->speed, direction);

    Ptr<Collider> c = giveCollider(o, 0x2f60);
    c->health = 0;
    c->damage = 0x333;
    if (stage == 1) {
        m->track = static_cast<Player*>(shooter)->track;
        m->walls = newCollider(nullptr, 1, 3, &m->track);
        m->walls->health = 0x1fa4;
        m->walls->radius = o->anim.def->hitRadius;
        m->walls->object = o;
    }
    addToWorld(m);
    return m;
}

void stepMissile(Behaviour* b) {
    Missile* m = static_cast<Missile*>(b);
    Object* o = m->object;
    Ptr<Collider> c = o->colliders;
    if (m->walls) {
        followPiece(&m->track, &o->world);  // on to the next piece of the canyon
        if (!m->track || (m->walls->flagBytes[2] & 0x80)) {
            dropCollider(&m->walls);
            explode(m);
            startDying(m);
            return;
        }
    }
    if (isHit(c) || isPast(m->time)) {
        if (m->walls) dropCollider(&m->walls);
        startDying(m);
    }
}

// ---- FarObject ----

Behaviour* addSaturn() { return addFarObject(&at<SpriteDef>(0x87240), &at<Vec>(0x319a6), 200, 0x31ce); }

Behaviour* addFarPlanet() { return addFarObject(&at<SpriteDef>(0x7b674), &at<Vec>(0x319b2), 200, 0x32d); }

Behaviour* addFarObject(SpriteDef* sprite, Vec* place, i32 distance, i32 size) {
    FarObject* b = create<FarObject>(address::doNothing, 0x716a4, 0x2000);
    Object* o = b->object;
    showSprite(o, sprite, address::drawAsDistantSprite);
    o->pos = *place;
    o->angle = noRotation;
    giveMotion(o, 0x10);
    b->place = *place;
    b->distance = distance;
    b->twiceDistance = distance * 2;
    b->size = size;
    b->sizeRatio = (size << 8) / b->twiceDistance;
    link(&farObjects, &o->node);
    link(&behaviours, &b->node);
    return b;
}

// ---- Asteroids ----

Behaviour* addRandomAsteroid() {
    Vec place;
    place.x = tableRandom(0x3201) - 0x1900;
    place.y = tableRandom(0x3201) - 0x1900;
    place.z = 0x9600;
    return addAsteroid(&place, 0);
}

Behaviour* addAsteroid(Vec* place, i32 roll) {
    Asteroid* a = create<Asteroid>(address::stepAsteroid, 0x716ac, EnemyObject);
    Object* o = a->object;
    showSprite(o, &at<SpriteDef>(0x7b618));
    o->pos = {place->x, place->y, camera.z + place->z};
    o->angle = {0, 0x8000, roll};
    giveMotion(o, 0x55a)->speed.z = -0x1e00;

    a->rock = giveCollider(o, 0xf34);
    o->colliders = nullptr;
    Ptr<Collider> c = giveCollider(o, 0x1f50);
    c->damage = 0x147;
    c->radius = c->radius * 2 / 3;
    addToWorld(a);
    return a;
}

void stepAsteroid(Behaviour* b) {
    Asteroid* a = static_cast<Asteroid*>(b);
    Object* o = a->object;
    Collider* c = o->colliders;
    if (isTouched(a->rock)) {
        for (int i = 0; i < 2; i++) sparkFromHit(a);  // splinters
        forgetHit(a->rock);
    }
    if (isHit(c)) forgetHit(c);
    if (ahead(o) < 0xa00 || isDestroyed(c)) {
        if (isDestroyed(c)) burst(a);
        dropCollider(&o->colliders);
        o->colliders = a->rock;  // so that it goes with the object
        startDying(a);
    }
}

// ---- Kamikazes ----

Behaviour* addRandomKamikaze() {
    Vec pos;
    pos.x = tableRandom(0x3201) - 0x1900;
    pos.y = tableRandom(1) - 0x1900;
    pos.z = camera.z + 0x7d00;
    return addKamikaze(&pos, tableRandom(1) - 0x1555);
}

Behaviour* addKamikaze(Vec* pos, i32 roll) {
    Kamikaze* k = create<Kamikaze>(address::stepKamikaze, 0x716b1, EnemyObject);
    Object* o = k->object;
    showSprite(o, &at<SpriteDef>(0x852bc));
    o->pos = *pos;
    o->angle = {0, -0x8000, roll};
    giveMotion(o, 0x5fa)->ownSpeed.z = 0x3200;
    Ptr<Collider> c = giveCollider(o, 0x1f31);
    c->health = 0x51;
    c->damage = 0x147;
    c->radius = 0x400;
    startHoming(&k->homing, &ship->world);
    addToWorld(k);
    return k;
}

void stepKamikaze(Behaviour* b) {
    Kamikaze* k = static_cast<Kamikaze*>(b);
    Object* o = k->object;
    Collider* c = o->colliders;
    if (isHit(c)) {
        flash(o);
        forgetHit(c);
    }
    home(o, &k->homing, ship->world, &at<Steering>(0x75ea4));
    if (ahead(o) < 0xa00 || isDestroyed(c)) {
        if (isDestroyed(c)) burst(k);
        startDying(k);
    }
}

// ---- Mine layers ----

constexpr i32 LastView = 6;  // sequences 0 to 6 of a mine layer show it from behind to front

Behaviour* addRandomMineLayer() {
    i32 radius = tableRandom(0x1901) + 0x3200;
    i32 wakeAt = tableRandom(0x9601) + 0x9600;
    i32 mines = tableRandom(6) + 10;
    i32 height = tableRandom(0x3201) - 0x1900;
    return addMineLayer(radius, wakeAt, mines, height, 0);
}

Behaviour* addMineLayer(i32 radius, i32 wakeAt, i32 mines, i32 height, i32 roll) {
    Behaviour* hub = create<Behaviour>(address::stepMineLayerHub, 0x716b6, 4);
    hub->object->pos = {0, 0, camera.z};
    hub->object->angle = {0, 0, roll};
    addToWorld(hub);

    MineLayer* layer = create<MineLayer>(address::stepMineLayer, 0x716be, EnemyObject);
    Object* o = layer->object;
    showSprite(o, &at<SpriteDef>(0x86fa4));
    o->pos = {radius, height, 0};
    o->angle = {0, 0, 0};
    giveMotion(o, 0x16a)->ownSpeed.z = 0x6400;
    Ptr<Collider> c = giveCollider(o, 0x1f31);
    c->health = 0x333;
    c->damage = 0x199;
    layer->wakeAt = wakeAt;
    layer->turnSpeed = 0xfea3800 / radius;
    layer->mineGap = 0x8000 / mines;
    addChild(hub, layer);
    return hub;
}

void stepMineLayerHub(Behaviour* hub) {
    if (hub->children->flags & 1) startDying(hub);
    stepChildren(hub);
}

void stepMineLayer(Behaviour* b) {
    enum : u32 { Approach, Turn, FlyBack };
    MineLayer* layer = static_cast<MineLayer*>(b);
    Object* o = layer->object;
    Motion* motion = o->motion;
    Collider* c = o->colliders;
    if (isTouched(c)) {
        forgetHit(c);
        flash(o);
    }
    if (isDestroyed(c)) {
        burst(layer);
        startDying(layer);
        return;
    }

    switch (layer->state) {
        case Approach:
            if (ahead(o) >= layer->wakeAt) {
                motion->turn.y = -layer->turnSpeed;
                layer->nextMine() = -layer->mineGap / 2;
                layer->sequence = 0;
                layer->state = Turn;
            }
            break;
        case Turn:
            if (o->angle.y < 0) {
                i32 view = (0xaaa - o->angle.y) / 0x1555;  // a new one every 30 degrees
                if (view != layer->sequence && view <= LastView) {
                    playSequence(o, view);
                    layer->sequence = view;
                }
                if (o->angle.y < layer->nextMine()) {
                    fire(layer, &at<Gun>(0x75ecc));
                    layer->nextMine() -= layer->mineGap;
                }
            } else {  // past half a turn
                playSequence(o, LastView);
                motion->turn.y = 0;
                layer->state = FlyBack;
            }
            break;
        case FlyBack:
            if (ahead(o) < 0x780) startDying(layer);
            break;
    }
}

Behaviour* addMine(Vec* pos) { return dropMine(nullptr, nullptr, pos, nullptr, nullptr); }

Behaviour* dropMine(Behaviour*, void*, Vec* pos, Vec*, Vec*) {
    Behaviour* mine = create<Behaviour>(address::stepMine, 0x716c6, 0x9000);
    Object* o = mine->object;
    showSprite(o, &at<SpriteDef>(0x871e4));
    o->pos = *pos;
    giveMotion(o, 0x408);
    giveCollider(o, 0x1f10)->damage = 0x147;
    addToWorld(mine);
    return mine;
}

void stepMine(Behaviour* b) {
    enum : u32 { Armed, Exploding };
    constexpr i32 Fading = 0x51;  // damage it loses with every frame of its explosion
    Object* o = b->object;
    Collider* c = o->colliders;
    if (o->world.z < camera.z) {
        startDying(b);
        return;
    }
    if (b->state == Armed) {
        if (isHit(c)) {
            burst(b);
            o->flags |= 4;
            c->flags |= 0x2004;
            b->state = Exploding;
        }
    } else if (b->state == Exploding) {
        c->damage -= Fading;
        if (c->damage <= 0)
            startDying(b);
        else
            c->radius += c->damage / Fading * 0x1aa;
    }
}

// ---- Mantas ----

Behaviour* addRandomManta() {
    Vec pos;
    pos.x = tableRandom(0x2801) - 0x1400;
    pos.y = tableRandom(0x2801) - 0x1400;
    pos.z = camera.z + 0xaf00;
    return addManta(&pos, &towardsShip, tableRandom(0x1e01) + 0x2800);
}

Behaviour* addManta(Vec* pos, Vec* angle, i32 speed) {
    Manta* manta = create<Manta>(address::stepManta, 0x716cb, EnemyObject);
    Object* o = manta->object;
    showSprite(o, &at<SpriteDef>(0x8697c));
    o->pos = *pos;
    o->angle = *angle;
    giveMotion(o, 0x1fa)->ownSpeed.z = speed;
    Ptr<Collider> c = giveCollider(o, 0x1f31);
    c->health = 0x333;
    c->damage = 0x199;
    manta->time = now + 0x28000;
    addMantaGun(manta);
    addToWorld(manta);
    return manta;
}

void stepManta(Behaviour* b) {
    Manta* manta = static_cast<Manta*>(b);
    Object* o = manta->object;
    Motion* motion = o->motion;
    Collider* c = o->colliders;
    if (isTouched(c)) {
        forgetHit(c);
        flash(o);
    }
    if (manta->gun) {
        if (isDestroyed(c)) {
            manta->gun->flags |= Leave;
            releaseChildren(manta);
        } else if (ahead(o) < 32000)
            manta->gun->flags |= Go;
        if (receive(manta, Go)) {  // the gun has dropped: off it goes, downwards
            motion->turn.x = 0xe38;
            motion->ownSpeed.z = 32000;
        }
        if (manta->gun->flags & 1) manta->gun = nullptr;
    }
    if (o->angle.x > 0x2000) motion->turn.x = 0;
    if (o->world.z < camera.z || isDestroyed(c)) {
        if (isDestroyed(c)) burst(manta);
        if (manta->gun) {  // the two count as one enemy, alive as long as the gun is
            manta->gun->object->liveCount = o->liveCount;
            o->liveCount = nullptr;
        }
        startDying(manta);
    }
    stepChildren(manta);
}

Behaviour* addMantaGun(Behaviour* b) {
    Manta* manta = static_cast<Manta*>(b);
    MantaGun* gun = create<MantaGun>(address::stepMantaGun, 0x716d1, EnemyObject);
    Object* o = gun->object;
    showSprite(o, &at<SpriteDef>(0x86c18));
    giveMotion(o, 0x10);
    o->pos.z = -0x355;
    Ptr<Collider> c = giveCollider(o, 0x1f31);
    c->health = 0x999;
    c->damage = 0x199;
    gun->manta = manta;
    manta->gun = gun;
    addChild(manta, gun);
    return gun;
}

FLY_VAR(Gun, mantaGunShot, 0x75f24);

// Takes the gun off its manta and lets it fly by itself.
static void setFree(MantaGun* gun) {
    Object* o = gun->object;
    unlink(&o->node);
    o->parent = nullptr;
    o->pos = o->world;
    link(&objects, &o->node);
    o->worldAngle = o->angle = towardsShip;
    unlink(&gun->node);
    link(&behaviours, &gun->node);
    o->motion->flags = 0x17a;
    o->motion->ownSpeed.z = 0x280;
    gun->time = now + mantaGunShot.interval;
}

void stepMantaGun(Behaviour* b) {
    enum : u32 { Hanging, Dropping, Turning, Waiting };
    MantaGun* gun = static_cast<MantaGun*>(b);
    Object* o = gun->object;
    Motion* motion = o->motion;
    Collider* c = o->colliders;
    if (isTouched(c)) {
        forgetHit(c);
        flash(o);
    }
    if (ahead(o) < 0xa00 || isDestroyed(c)) {
        if (isDestroyed(c)) burst(gun);
        startDying(gun);
        return;
    }

    if (gun->state == Hanging) {  // leaving this state, it acts in the new one at once
        if (receive(gun, Go)) {
            motion->flags = 0x5a;
            motion->speed.y = 0x780;
            gun->state = Dropping;
        } else if (receive(gun, Leave)) {
            setFree(gun);
            gun->state = Waiting;
        }
    }
    switch (gun->state) {
        case Dropping:
            if ((gun->manta->flags & 1) || o->pos.y >= 0x500) {
                gun->manta->flags |= Go;
                gun->manta = nullptr;
                setFree(gun);
                gun->yaw = 0x8000;
                gun->state = Turning;
            }
            break;
        case Turning:
            if (turnTowards(o, gun->yaw, gun->pitch, &at<Steering>(0x75efc))) {
                fire(gun, &mantaGunShot);
                gun->time = now + mantaGunShot.interval;
                gun->state = Waiting;
            }
            break;
        case Waiting:
            if (isPast(gun->time)) {  // the next shot goes up to 25 degrees off
                gun->yaw = 0x8000 - 0x11c7 + randomBelow(0x238e);
                gun->pitch = randomBelow(0x238e) - 0x11c7;
                gun->state = Turning;
            }
            break;
    }
}

// ---- Antibodies ----

constexpr i32 AntibodySpeed = 0x3200;
constexpr i32 AntibodyPause = 0x2aaa;  // between two shots, and after a hit

Behaviour* addRandomAntibody() {
    Vec pos;
    pos.x = tableRandom(0x6401) - 0x3200;
    pos.y = tableRandom(0x6401) - 0x3200;
    pos.z = camera.z + 0xaf00;
    return addAntibody(&pos, &towardsShip);
}

Behaviour* addAntibody(Vec* pos, Vec* angle) {
    Antibody* a = create<Antibody>(address::stepAntibody, 0x716d9, EnemyObject);
    Object* o = a->object;
    showSprite(o, &at<SpriteDef>(0x7b0c0));
    o->pos = *pos;
    o->angle = *angle;
    giveMotion(o, 0x5fa)->ownSpeed.z = AntibodySpeed;
    Ptr<Collider> c = giveCollider(o, 0x1f31);
    c->health = 0xa3;
    c->damage = 0x147;
    startHoming(&a->homing, &ship->world);
    a->time = now + AntibodyPause;
    addToWorld(a);
    return a;
}

void stepAntibody(Behaviour* b) {
    Antibody* a = static_cast<Antibody*>(b);
    Object* o = a->object;
    Motion* motion = o->motion;
    Collider* c = o->colliders;
    if (isHit(c)) {
        flash(o);
        forgetHit(c);
        a->time = now + AntibodyPause;
    }
    i32 missing = AntibodySpeed - motion->ownSpeed.z;
    motion->accel.z = motion->ownSpeed.z < AntibodySpeed ? std::min((missing * 16) >> 1, 0x4b00) : 0;
    if (isPast(a->time) && facesTarget(o, ship, 0x6eda)) {  // it looks at the ship
        fire(a, &at<Gun>(0x75fa4));
        fire(a, &at<Gun>(0x75fd4));
        a->time = now + AntibodyPause;
        motion->accel.z = 0;
    }

    if (!(a->homing.flags & 1) || a->homing.distance > 0x1e00)
        home(o, &a->homing, ship->world, &at<Steering>(0x75f54));
    else if (o->world.z > ship->world.z)  // too near: turns away
        home(o, &a->homing, {o->world.x, o->world.y, o->world.z + 0x1e00}, &at<Steering>(0x75f7c));

    if (ahead(o) < 0x380 || isDestroyed(c)) {
        if (isDestroyed(c)) burst(a);
        startDying(a);
    }
}

}  // namespace fly

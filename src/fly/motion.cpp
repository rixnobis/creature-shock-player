// Sound effects, the camera, moving all objects, behaviours, steering towards a target, and what is in view.
#include "motion.h"

#include <algorithm>

#include "functions.h"

namespace fly {

namespace {

// Functions of the other parts.
constexpr Fn Sine{0x27ee4}, Cosine{0x27eb7}, ArcSine{0x27fbf}, Angle{0x28038}, SquareRoot{0x23f22};
constexpr Fn MatrixOf{0x2816d}, MatrixForMoving{0x2835e}, MatrixOfAngles{0x28a08};
constexpr Fn ToOwnAxes{0x295a8}, ToWorldAxes{0x29669}, ToWorldAxesFine{0x2973f};
constexpr Fn StepAnimation{0x247cb}, StartSprite{0x2474a}, StartModel{0x2a2ab}, DropColliders{0x3b827};
constexpr Fn FindTrack{0x40b22}, KeepShipInside{0x31436}, ToCameraSpace{0x2a436}, ReleaseModelCopy{0x2b82c};
// Kept in objects and behaviours.
constexpr Fn DrawModel{0x2d39e}, DrawSprite{0x2c4e9};
constexpr Fn Die{0x26936}, WaitForEnd{0x26a20}, DriftOutOfView{0x26b39}, OnShowStep{0x27d93};

i32 absolute(i32 v) { return v < 0 ? -v : v; }

// v, but no further from 0 than `most`.
i32 limit(i32 v, i32 most) { return v < 0 ? std::max(v, -most) : std::min(v, most); }

i32 sum3squares(const Vec& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }

void add(Vec& a, const Vec& b) {
    a.x += b.x;
    a.y += b.y;
    a.z += b.z;
}

Vec minus(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

// The part of v that belongs to this frame.
Vec inFrame(const Vec& v, int shift) {
    return {v.x * frameTime >> shift, v.y * frameTime >> shift, v.z * frameTime >> shift};
}

void approach(i32& v, i32 goal, i32 step) {
    if (v < goal)
        v = std::min(v + step, goal);
    else
        v = std::max(v - step, goal);
}

// Names are constants of the program.
template <class T>
void setName(T* owner, u32 name, u32 length) {
    memcpy(mem + addressOf(owner->name), mem + name, length);
}

}  // namespace

// ---- Numbers that run through a table ----

Cycle* startCycle(u32 owner, u32* table, u32* target, i32 count) {
    Cycle* c = as<Cycle>(take(&cyclePool, false));
    if (!c) return nullptr;
    c->owner = owner;
    c->count = count;
    c->table = table;
    c->target = target;
    c->index = 0;
    link(&cycles, &c->node);
    return c;
}

void stepCycles(Cycle* first) {
    for (Cycle* c = first; c; c = nextOf(c)) {
        if (++c->index >= c->count) c->index = 0;
        *c->target = c->table[c->index];
    }
}

// ---- Sound effects ----

void playEffect(i32 effect) {
    switch (effect) {
        case 0: playSound(smallExplosionSound, 4); break;
        case 1: playSound(bigExplosionSound, 5); break;
        case 2: playSound(explosionSound, 6); break;
        case 3: playSound(enemyLaserSound, 5); break;
        case 4: playSound(laserSound, 6); break;
        case 5: loopSound(engineSound, 7); break;
    }
}

// ---- The camera ----

Camera* followWithCamera(Behaviour* leader, Fn step) { return makeCamera(leader, 0xc80, step); }

Camera* makeCamera(Behaviour* leader, i32 distance, Fn step) {
    Camera* c = static_cast<Camera*>(newBehaviour(step, sizeof(Camera), 0));
    setName(c, 0x71640, 7);
    c->distance = distance;
    c->followed = leader->object;
    if (c->followed) {
        camera = c->followed->pos;
        camera.z -= distance;
    } else
        camera = {};
    c->object = &cameraObject;
    theCamera = c;
    return c;
}

// Open space: the camera stays behind the ship, and moves less than the ship does so that it can be seen to move.
void followInSpace(Camera* c) {
    Object* self = c->object;
    if (c->followed->flags & Gone) {
        c->object = nullptr;
        startDying(c);
    }
    const View& view = *scenery->view;
    const Vec& ship = c->followed->world;
    i32 x = (view.halfWidth - 0x600) * ship.x / view.halfWidth;
    i32 y = (view.halfHeight - 0x500) * ship.y / view.halfHeight;
    self->world.z = ship.z - c->distance;
    approach(self->world.x, x, frameTime * 0x3c00 >> 15);
    approach(self->world.y, y, frameTime * 0x2580 >> 15);
}

// The controls of the ship fly the camera. Left over from the making of the game, nothing starts it.
void flyCameraByControls(Camera* c) {
    i32 step = frameTime * 0x3ffc;
    if (controlBits & 1) c->angle.z -= step;
    if (controlBits & 2) c->angle.z += step;
    if (controlBits & 8) c->angle.y += step;
    if (controlBits & 4) c->angle.y -= step;
    if (controlBits & 0x10) c->angle.x += step;
    if (controlBits & 0x20) c->angle.x -= step;
    if (controlBits & 0x3f) call(MatrixOfAngles, c->angle.x, c->angle.y, c->angle.z, &cameraMatrix);
    if (!(controlBits & 0x180)) return;
    Vec move{};
    if (controlBits & 0x80) move.z = frameTime * 0x3e80;
    if (controlBits & 0x100) move.z = frameTime * -0x3e80;
    call(ToWorldAxes, &move, &cameraStep, &cameraMatrix);
    add(c->object->world, cameraStep);
}

namespace {

// How fast to go sideways to be there when the ship, `ahead` away, is too. The original divides by 0 when it is there.
i32 speedToMeet(i32 way, i32 speed, i32 ahead) { return ahead ? absolute(way * speed / ahead) : 0; }

}  // namespace

// The canyon: the camera also has to follow its bends. `middle` runs to the middle of the next piece of the canyon,
// and the ship moves around it.
void followInCanyon(Camera* c) {
    Object* self = c->object;
    const Vec& ship = c->followed->world;
    self->world.z = ship.z - c->distance;
    c->middle.z = self->world.z;

    const Vec way = minus(c->nextMiddle, c->middle);
    i32 sideways = 0, upwards = 0;
    if (shipSpeed > 0) {
        if (!(c->turning & 1)) {
            c->sideways = speedToMeet(way.x, shipSpeed, way.z);
            c->upwards = speedToMeet(way.y, shipSpeed, way.z);
            c->turning |= 1;
        }
        sideways = c->sideways;
        upwards = c->upwards;
    } else if (shipSpeed < 0) {
        if (way.z > 0) {
            sideways = absolute(shipSpeed) >> 4;
            upwards = absolute(shipSpeed) >> 3;
        } else {
            sideways = speedToMeet(way.x, shipSpeed * 8, way.z);
            upwards = speedToMeet(way.y, shipSpeed * 8, way.z);
        }
    }
    if (sideways) approach(c->middle.x, c->nextMiddle.x, sideways * frameTime >> 15);
    if (upwards) approach(c->middle.y, c->nextMiddle.y, upwards * frameTime >> 15);

    const View& view = *scenery->view;
    i32 x = c->middle.x + (view.halfWidth - 0x600) * (ship.x - c->middle.x) / view.halfWidth;
    i32 y = c->middle.y + (view.halfHeight - 0x500) * (ship.y - c->middle.y) / view.halfHeight;
    approach(self->world.x, x, frameTime * 0x3c00 >> 15);
    approach(self->world.y, y, frameTime * 0x1e00 >> 15);

    c->angle = {};
    cameraPitch = c->angle.x;
    cameraYaw = c->angle.y;
    cameraRoll = c->angle.z;
    call(MatrixOfAngles, c->angle.x, c->angle.y, c->angle.z, &cameraMatrix);
    call(FindTrack, &c->track, &self->world);
}

// ---- Moving ----

// The ship first, as the others may move with it; then the camera, then all the rest. The ship is in one of the lists
// too: without its motion record it is only put in its place there.
void moveEverything() {
    Ptr<Motion> shipMotion = nullptr;
    if (ship) {
        moveObject(ship, ship->motion);
        const Pilot* pilot = static_cast<Pilot*>(ship->behaviour.get());
        call(KeepShipInside, ship.get(), pilot->controls.a + 0x3c);
        shipSpeed = (ship->motion->step.z << 15) / frameTime;
        shipMotion = ship->motion;
        ship->motion = nullptr;
    }
    if (theCamera->step) call(theCamera->step, theCamera.get());
    moveObjects(as<Object>(objects));
    moveObjects(as<Object>(objects2));
    moveObjects(as<Object>(objects3));
    if (ship) ship->motion = shipMotion;
}

void moveObjects(Object* first) {
    for (Object* o = first; o; o = nextOf(o)) {
        moveObject(o, o->motion);
        if (o->children) moveObjects(as<Object>(o->children));
    }
}

namespace {

// Speed and way of this frame.
void accelerate(Object* o, Motion* m, u32 flags) {
    const bool onTime = flags & OnTime;
    const Vec push = onTime ? inFrame(m->accel, 14) : m->accel;
    if (flags & AlongOwnAxes) {
        Matrix* matrix = call<Matrix*>(onTime ? MatrixForMoving : MatrixOf, o);
        if (flags & Falls) {
            Vec down;
            call(ToOwnAxes, &gravity, &down, matrix);
            add(m->ownSpeed, inFrame(down, 14));
        }
        if (flags & Accelerates) add(m->ownSpeed, push);
        call(ToWorldAxesFine, &m->ownSpeed, &m->speed, matrix, 3);
        if (onTime) {
            matrixChanged(o);
            call(MatrixOf, o);
        }
    } else {
        // Only z of the gravity counts here.
        if (flags & Falls) m->speed.z += gravity.z * frameTime >> 14;
        if (flags & Accelerates) add(m->speed, push);
    }
    if (onTime)
        m->step = {frameTime * (m->speed.x >> 3) >> 12, frameTime * (m->speed.y >> 3) >> 12,
                   frameTime * (m->speed.z >> 3) >> 12};
    else
        m->step = m->speed;
}

void turn(Object* o, Motion* m, u32 flags) {
    const bool onTime = flags & OnTime;
    if (flags & TurnAccelerates) add(m->turn, onTime ? inFrame(m->turnAccel, 15) : m->turnAccel);
    add(o->angle, onTime ? inFrame(m->turn, 15) : m->turn);
    o->angle = {i16(o->angle.x), i16(o->angle.y), i16(o->angle.z)};
    matrixChanged(o);
}

}  // namespace

// An object without a motion record still goes where its parent goes.
void moveObject(Object* o, Motion* m) {
    if (!m) {
        placeInWorld(o);
        return;
    }
    const u32 flags = m->flags;
    if (flags & MotionOff) return;
    const bool moves = flags & (Moves | MovesOnce);
    if (moves && (flags & HasSpeed))
        accelerate(o, m, flags);
    else
        m->step = {};
    if (moves && (flags & Turns)) turn(o, m, flags);

    if (!o->parent && (flags & WithShip)) m->step.z += shipSpeed * frameTime >> 15;
    add(o->pos, m->step);
    placeInWorld(o);

    if ((flags & (Animates | AnimatesOnce)) && call<i32>(StepAnimation, o) == 1) m->flags |= AnimationEnded;
    m->flags &= ~(MovesOnce | AnimatesOnce);
}

void placeInWorld(Object* o) {
    Object* parent = o->parent;
    if (!parent) {
        o->world = o->pos;
        o->worldAngle = {i16(o->angle.x), i16(o->angle.y), i16(o->angle.z)};
        return;
    }
    Vec offset;
    call(ToWorldAxes, &o->pos, &offset, call<Matrix*>(MatrixOf, parent));
    o->world = parent->world;
    add(o->world, offset);
    const Matrix* m = call<Matrix*>(MatrixOf, o);
    o->worldAngle.x = -call<i32>(ArcSine, m->m[1][2]);
    o->worldAngle.y = call<i32>(Angle, m->m[0][2], m->m[2][2]);
    o->worldAngle.z = call<i32>(Angle, m->m[1][0], m->m[1][1]);
}

// ---- Behaviours ----

void removeAllBehaviours() {
    releaseList(&behaviours);
    release(theCamera);
    theCamera = nullptr;
}

void releaseList(Ptr<Node>* list) {
    for (Node* n = *list; n;) {
        Node* next = n->next;
        release(n);
        n = next;
    }
    *list = nullptr;
}

Behaviour* newBehaviour(Fn step, u32 size, u32 state) {
    Behaviour* b = static_cast<Behaviour*>(allocateClear(size));
    if (!b) return nullptr;
    b->size = size;
    b->step = step;
    b->state = state;
    return b;
}

void removeBehaviour(Behaviour* b) {
    if (b->node.prev) unlink(&b->node);
    if (b->object) removeObject(b->object);
    release(b);
}

void runBehaviours(Behaviour* first) {
    for (Behaviour* b = first; b;) {
        Behaviour* next = nextOf(b);  // b may remove itself
        if (b->step) call(b->step, b);
        b = next;
    }
}

void runAllBehaviours() {
    runBehaviours(as<Behaviour>(behaviours));
    stepCycles(as<Cycle>(cycles));
}

void doNothing(Behaviour*) {}

// The object is out of the game at once, but both are removed only when the behaviour has its next turn: others may
// still look at them in this frame.
Behaviour* startDying(Behaviour* b) {
    for (Behaviour* child = b->children; child; child = nextOf(child)) startDying(child);
    setName(b, 0x71648, 6);
    b->flags |= 1;
    if (Object* o = b->object) {
        o->flags |= Gone | Invisible;
        dropMotion(o);
        call(DropColliders, &o->colliders);
    }
    b->step = Die;
    return b;
}

void die(Behaviour* b) {
    if (b->node.prev) unlink(&b->node);
    removeBehaviour(b);
}

Behaviour* removeAfter(Object* o, i32 time) {
    Behaviour* b = newBehaviour(WaitForEnd, sizeof(Behaviour), 0);
    setName(b, 0x7164e, 8);
    if (o) {
        b->object = o;
        o->behaviour = b;
    }
    b->time = now + time;
    return b;
}

void waitForEnd(Behaviour* b) {
    Object* o = b->object;
    bool ended = now - b->time >= 0;
    if (!ended && o) ended = call<i32>(StepAnimation, o) == 1 && (o->flags & EndsWithAnimation);
    if (ended) startDying(b);
}

Behaviour* drift(Object* o) {
    Behaviour* b = newBehaviour(DriftOutOfView, sizeof(Behaviour), 0);
    setName(b, 0x71656, 7);
    b->object = o;
    o->behaviour = b;
    return b;
}

// The name is one byte too long: its end falls on the first byte of the behaviour's own data.
Behaviour* startDrifting(Behaviour* b) {
    setName(b, 0x7165e, 9);
    b->step = DriftOutOfView;
    return b;
}

void driftOutOfView(Behaviour* b) {
    const Object* o = b->object;
    if ((o->flags & OutOfView) || ((o->motion->flags & AnimationEnded) && (o->flags & EndsWithAnimation)))
        startDying(b);
}

// ---- Steering ----

void setTarget(Target* t, Vec* at) {
    t->flags = 0;
    t->distance = 0;
    t->at = *at;
}

namespace {

struct Aim {
    i32 yaw, pitch, distance;
};

Aim aimAt(const Object* o, const Target* t) {
    const Vec d = minus(t->at, o->world);
    Aim a;
    a.yaw = call<i32>(Angle, d.x, d.z);
    a.pitch = call<i32>(Angle, -d.y, call<i32>(SquareRoot, d.x * d.x + d.z * d.z));
    a.distance = call<i32>(SquareRoot, sum3squares(d));
    return a;
}

// Notes whether the target comes closer; true from the first frame on in which it does no longer.
u8 watchDistance(Target* t, i32 distance) {
    if (distance < t->distance)
        t->flagBytes[0] |= 1;
    else if (t->flagBytes[0] & 1)
        t->flagBytes[0] |= 2;
    t->distance = distance;
    return t->flagBytes[0] & 2;
}

// Keeps a craft near the direction it flies in, along the canyon or back. `right` is the first yaw that counts as one
// to the right when it flies back.
i32 limitYaw(const Object* o, i32 yaw, i32 most, i32 right) {
    if (!most) return yaw;
    if (o->worldAngle.y > -0x4000 && o->worldAngle.y < 0x4000) return limit(yaw, most);
    const i32 back = 0x8000 - most;
    if (yaw >= right && yaw < back) return back;
    if (yaw < 0 && yaw > -back) return -back;
    return yaw;
}

i32 yawMissing(const Object* o, i32 yaw) { return i16(yaw - o->worldAngle.y); }

i32 shifted(i32 angle, i32 shift) { return angle << (shift & 31); }

// The roll for a turn: the more the nose points up or down the less, none from 45 degrees on.
i32 rollFor(const Object* o, const Steering* s, i32 yaw) {
    i32 most = 0x4000 - 2 * absolute(o->worldAngle.x);
    if (most <= 0) return 0;
    most = std::min(o->motion->ownSpeed.z * s->maxRoll >> 8, most);
    return limit(yaw * s->rollForYaw >> 8, most);
}

// Pitch and roll of a craft that leans into its turns.
void turnNoseAndLean(Object* o, const Steering* s, i32 pitch, i32 yaw) {
    Motion* m = o->motion;
    const i32 roll = rollFor(o, s, yaw);
    const i32 pitchSpeed = m->ownSpeed.z * s->pitchSpeed >> 8;
    m->turn.x = limit(shifted(pitch - o->worldAngle.x, s->pitchShift), pitchSpeed);
    m->turn.z = limit(shifted(roll - o->worldAngle.z, s->rollShift), s->rollSpeed);
}

}  // namespace

// Flies to a target like an aeroplane. True when it has been passed.
u8 steerTo(Object* o, Target* t, Steering* s) {
    const Aim a = aimAt(o, t);
    const i32 yaw = yawMissing(o, limitYaw(o, a.yaw, s->maxYaw, 0));
    turnNoseAndLean(o, s, limit(a.pitch, s->maxPitch), yaw);

    const i32 byRoll = o->worldAngle.z * s->yawForRoll >> 8;
    const i32 wanted = shifted(yaw, s->yawShift);
    i32& turn = o->motion->turn.y;
    if (!s->maxYaw)
        turn = byRoll;
    else if ((wanted ^ byRoll) < 0)
        turn = 0;  // still leans to the other side
    else
        turn = limit(wanted, absolute(byRoll));
    return watchDistance(t, a.distance);
}

// Rolls until the target is straight above or below, and pulls the nose to it.
u8 rollTo(Object* o, Target* t, Steering* s) {
    Motion* m = o->motion;
    Vec d = minus(t->at, o->world);
    steeringMatrix = call<Matrix*>(MatrixOf, o);
    call(ToOwnAxes, &d, &d, steeringMatrix.get());
    i32 roll = call<i32>(Angle, d.x, -d.y);
    const i32 pitch = call<i32>(Angle, -d.y, call<i32>(SquareRoot, d.x * d.x + d.z * d.z));
    const i32 distance = call<i32>(SquareRoot, sum3squares(d));
    if (roll < -0x4000)
        roll += 0x8000;
    else if (roll > 0x4000)
        roll -= 0x8000;

    const i32 pull = limit(shifted(pitch, s->pitchShift), s->rollSpeed);
    m->turn.x = call<i32>(Sine, o->worldAngle.z) * pull >> 15;
    m->turn.y = call<i32>(Cosine, o->worldAngle.z) * pull >> 15;
    m->turn.z = limit(shifted(roll, s->rollShift), s->rollSpeed);
    return watchDistance(t, distance);
}

// As steerTo, but only the roll makes the craft fly a curve.
u8 bankTo(Object* o, Target* t, Steering* s) {
    const Aim a = aimAt(o, t);
    const i32 yaw = yawMissing(o, limitYaw(o, a.yaw, s->maxYaw, 1));
    turnNoseAndLean(o, s, limit(a.pitch, s->maxPitch), yaw);
    o->motion->turn.y = o->worldAngle.z * s->yawForRoll >> 8;
    return watchDistance(t, a.distance);
}

u8 turnTo(Object* o, Target* t, Steering* s) {
    const Aim a = aimAt(o, t);
    return turnTowards(o, a.yaw, a.pitch, s);
}

// Turns without leaning. True when the direction is reached, to a degree.
u8 turnTowards(Object* o, i16 yaw, i16 pitch, Steering* s) {
    constexpr i32 Degree = 0x10000 / 360;
    if (absolute(o->worldAngle.x - pitch) < Degree && absolute(o->worldAngle.y - yaw) < Degree) return 1;
    Motion* m = o->motion;
    const i32 missing = yawMissing(o, limitYaw(o, yaw, s->maxYaw, 1));
    m->turn.x = limit(shifted(limit(pitch, s->maxPitch) - o->worldAngle.x, s->pitchShift), s->pitchSpeed);
    m->turn.y = shifted(missing, s->yawShift);
    return 0;
}

// ---- An object on show in front of the camera. Nothing in the game does this ----

namespace {

constexpr u32 ShowMotion = Moves | OnTime | HasSpeed | Turns | Animates;

Behaviour* showNew(Object* o, Fn start, Fn draw) {
    call(start, &o->anim);
    o->draw = draw;
    setNaturalSize(o);
    link(&objects, &o->node);
    return show(o);
}

}  // namespace

Behaviour* show(Object* o) {
    Behaviour* b = newBehaviour(OnShowStep, sizeof(Behaviour), 0);
    setName(b, 0x71667, 8);
    b->object = o;
    o->behaviour = b;
    o->flags |= OnShow;
    o->pos = camera;
    o->pos.z += o->size + 0x1900;
    call(DropColliders, &o->colliders);
    giveMotion(o, ShowMotion);
    link(&behaviours, &b->node);
    return b;
}

Behaviour* startShowing(Behaviour* b) {
    setName(b, 0x71667, 8);
    if (Object* o = b->object) {
        o->flags |= OnShow;
        o->pos = camera;
        add(o->pos, showOffset);
        call(DropColliders, &o->colliders);
        giveMotion(o, ShowMotion);
    }
    b->step = OnShowStep;
    link(&behaviours, &b->node);
    return b;
}

Behaviour* showModel(ModelDef* model, u32 flags) {
    Object* o = newObject();
    setName(o, 0x71667, 8);
    o->flags = flags;
    o->anim.model = model;
    return showNew(o, StartModel, DrawModel);
}

Behaviour* showSprite(SpriteDef* sprite, u32 flags) {
    Object* o = newObject();
    setName(o, 0x71667, 8);
    o->flags = flags;
    o->anim.def = sprite;
    return showNew(o, StartSprite, DrawSprite);
}

void onShow(Behaviour*) {}

void putNear(Object* o, Object* origin, Vec* offset) {
    o->pos = *offset;
    if (origin) add(o->pos, origin->world);
}

// ---- Objects, and what is in view ----

void matrixChanged(Object* o) {
    o->flags &= ~MatrixValid;
    for (Object* child = as<Object>(o->children); child; child = nextOf(child)) matrixChanged(child);
}

void forgetSightings() {
    sightings = nullptr;
    resetPool(&sightingPool);
}

void forgetObjects() {
    objects3 = nullptr;
    objects2 = nullptr;
    objects = nullptr;
    resetPool(&objectPool);
}

// `at` is in camera space. Notes in the object on which side it is out of view.
bool isInView(Object* o, Vec* at) {
    const View& view = *scenery->view;
    const i32 radius = o->radius;
    u32 out = 0;
    if (at->z + radius < view.nearest)
        out = TooNear;
    else if (at->z - radius > view.farthest)
        out = TooFar;
    else if (absolute(at->x) - radius >= view.seenWidth)
        out = OutSideways;
    else if (absolute(at->y) - radius >= view.seenHeight)
        out = OutUpOrDown;
    o->flags = (o->flags & ~OutOfView) | out;
    return !out;
}

// Puts the objects that are in view, and their children, in the list of sightings, the farthest first.
void sightObjects(Object* first) {
    for (Object* o = first; o; o = nextOf(o)) {
        Vec at;
        bool seen = true;
        if (o->flags & InCameraSpace)
            at = o->pos;
        else {
            if (o->flags & OutOfView)
                o->flags |= WasOutOfView;
            else
                o->flags &= ~WasOutOfView;
            if (cameraLevel)
                at = minus(o->world, camera);
            else
                call(ToCameraSpace, o, &at);
            seen = isInView(o, &at);
        }
        if (seen) {
            // There are as many sightings as objects: the pool cannot be empty.
            Sighting* s = as<Sighting>(take(&sightingPool, false));
            s->at = at;
            s->object = o;
            Ptr<Node>* place = &sightings;
            while (*place && at.z <= as<Sighting>(*place)->at.z) place = &(*place)->next;
            link(place, &s->node);
        }
        if (o->children) sightObjects(as<Object>(o->children));
    }
}

void drawSightings() {
    for (Sighting* s = as<Sighting>(sightings); s; s = nextOf(s)) {
        Object* o = s->object;
        const u32 kind = o->flags & KindMask;
        if (!(o->flags & Invisible) && (kind == 0 || kind == 2)) call(o->draw, o, &s->at);
    }
}

Object* newObject() { return as<Object>(take(&objectPool, true)); }

bool removeObject(Object* o) {
    if ((o->flags & KindMask) && (o->anim.model->flags & 4)) call(ReleaseModelCopy, o->anim.model.get());
    if (o->liveCount) --*o->liveCount;
    dropMotion(o);
    call(DropColliders, &o->colliders);
    if (o->node.prev) unlink(&o->node);
    return giveBack(&objectPool, &o->node);
}

// Sprites and models have their natural radius at the same place. For a model the word that is the scale of a sprite
// holds its flags, and drawScale means nothing: drawing a model does not read it.
void setSize(Object* o, u32 size) {
    o->size = size;
    if (o->flags & Invisible) {
        o->drawScale = 0;
        o->sizeRatio = 0;
        return;
    }
    const u32 natural = o->anim.def->radius;
    o->sizeRatio = (size << 16) / natural;
    o->drawScale = size == natural ? 0 : size * o->anim.def->scale / natural;
}

void setNaturalSize(Object* o) {
    const bool visible = !(o->flags & Invisible);
    o->sizeRatio = visible ? 0x10000 : 0;
    o->size = visible ? o->anim.def->radius : 0;
}

// ---- Models whose textures all have the same side up. Nothing in the game calls this ----

// Makes the highest side of a wall, or the farthest side of a floor, the first one. Corners are stored from the end of
// the first side on.
void turnQuad(Mesh* mesh, Quad* q) {
    constexpr u32 ScreenCorners = 0xdf0dc, ViewCorners = 0xd3b30;
    if (q->flags & 0x10) return;

    Vec up{0, -0x7fff, 0};
    if (absolute((q->normal.x * up.x + q->normal.y * up.y + q->normal.z * up.z) >> 15) > 0x7ba2) up = {0, 0, 0x7fff};

    u32 corner[4];
    for (int i = 0; i < 4; i++) corner[i] = (q->screen[i].a - ScreenCorners) / sizeof(Vec);
    auto along = [&](int i) {
        const i16* v = mesh->vertices + 3 * corner[i];
        const i16* next = mesh->vertices + 3 * corner[(i + 1) & 3];
        return ((next[0] - v[0]) * up.x + (next[1] - v[1]) * up.y + (next[2] - v[2]) * up.z) >> 15;
    };
    i32 most = -0x7fff;
    int first = 0;
    for (int i = 0; i < 4; i++)
        if (along(i) > most) {
            most = along(i);
            first = i;
        }
    for (int i = 0; i < 4; i++) {
        const u32 c = corner[(first + 1 + i) & 3];
        q->view[i] = Ptr<Vec>::at(ViewCorners + c * 16);
        q->screen[i] = Ptr<Vec>::at(ScreenCorners + c * sizeof(Vec));
    }
}

void turnQuads(Mesh* mesh) {
    for (u32 i = 0; i < u32(mesh->quadCount); i++) turnQuad(mesh, &mesh->quads[i]);
}

void turnModel(ModelDef* model) {
    for (u32 i = 0; i < model->meshCount; i++)
        for (Mesh& mesh : model->meshes[i].detail) turnQuads(&mesh);
}

}  // namespace fly

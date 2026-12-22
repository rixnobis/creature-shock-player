// The player's ship: mouse, steering, engine, weapon, and its way through the canyon.
#include "pilot.h"

#include <algorithm>

namespace fly {

namespace {

constexpr Fn StepPlayer = address::stepPlayer;
constexpr Fn StepControls = address::stepControls;
constexpr Fn StepWeapons = address::stepWeapons;
constexpr Fn DrawTurnedSprite = address::drawShip;

constexpr i32 NormalSpeed = 0x2000;
constexpr i32 FullShield = 0x2000;
constexpr u32 LastTrack = 0x8a8bc;

FLY_VAR(const Vec, startPosition, 0x2fed8);
FLY_VAR(SpriteDef, shipSprite, 0xb1850);
FLY_VAR(i32, shipBox, 0xb1878);
FLY_VAR(ShipSteering, shipSteering, 0xe1ed0);
FLY_VAR(const ShipSteering, defaultSteering, 0x75abf);
FLY_VAR(Launcher, shipWeapon, 0x75b17);
FLY_VAR(i32, windPhaseX, 0x75b93);
FLY_VAR(i32, windPhaseZ, 0x75b97);
FLY_VAR(Ptr<Matrix>, currentMatrix, 0xd2b44);

// The mouse functions store through pointers, so they need a place in this memory: just above the heap.
FLY_VAR(i32, mouseX, HeapEnd);
FLY_VAR(i32, mouseY, HeapEnd + 4);
constexpr i32 MouseCentreX = 160, MouseCentreY = 100;

i32 perFrame(i32 perSecond) { return (perSecond * frameTime) >> 15; }

// The most recent push of a hit.
Vec& blow(Collider* c) { return *reinterpret_cast<Vec*>(&c->unknown24[1]); }

void add(Vec& a, const Vec& b) {
    a.x += b.x;
    a.y += b.y;
    a.z += b.z;
}

void subtract(Vec& a, const Vec& b) {
    a.x -= b.x;
    a.y -= b.y;
    a.z -= b.z;
}

// Above normal speed the ship turns only a quarter as much faster.
i32 steeringSpeed(i32 speed) {
    return speed > NormalSpeed ? (speed - NormalSpeed) / 4 + NormalSpeed : speed;
}

}  // namespace

Player* makePlayer() { return makePlayerAt(&startPosition, &shipSprite, &controlBits, &shipSteering, &shipWeapon); }

Player* makePlayerAt(const Vec* pos, SpriteDef* sprite, u32* input, ShipSteering* steering, Launcher* weapon) {
    Player* p = static_cast<Player*>(newBehaviour(StepPlayer, u32(sizeof(Player)), 0));
    copyName(p->name, 0x71688);
    p->input = input;

    Object* o = newObject();
    copyName(o->name, 0x71688);
    p->object = o;
    o->behaviour = p;
    o->flags = 0x4000;
    o->anim.def = sprite;
    startAnimation(&o->anim);
    o->draw = DrawTurnedSprite;
    setNaturalSize(o);

    p->controls = makeControls(p, steering, input);
    p->throttle.speed = NormalSpeed;
    p->throttle.rest = p->throttle.speed;
    p->throttle.flags = 0;
    p->weapons = makeWeapons(p, weapon, input);

    o->pos = *pos;
    o->angle = {0, 0, 0};
    giveMotion(o, 0xca);

    o->colliders = addCollider(o, 0x2f63, 1, (o->flags & 0x3000) >> 12, &shipBox);
    o->colliders->health = FullShield;
    o->colliders->damage = 0x666;

    Collider* sensor = addCollider(0, 9, 0, 3, &p->track);
    sensor->health = 0x1fa4;
    sensor->radius = o->anim.def->hitRadius;
    sensor->object = o;
    p->wallSensor = sensor;

    link(&objects, &o->node);
    link(&behaviours, &p->node);
    return p;
}

void stepPlayer(Player* p) {
    Object* o = p->object;
    Collider* hull = o->colliders;
    auto spark = [p] { attachedSparkFromHit(p); };

    if (p->wallSensor->flagBytes[2] & 0x80) {
        p->wallSensor->flagBytes[2] &= 0xe;
        for (int i = 0; i < 4; i++) spark();
    }
    if (hull->flagBytes[2] & 0xf0) {
        playEffect(2);
        o->flagBytes[3] |= 2;
        if (hull->flagBytes[2] & 2)
            for (int i = 0; i < 2; i++) spark();
        hull->flagBytes[2] &= 0xf;
    }
    if (hull->flagBytes[3] & 0xf0) {
        shipLost = true;
        // The engine dies down.
        p->throttle.flags = Throttle::On | 0x20;
        p->throttle.target = 0;
        p->throttle.rate = 0x1000;
        p->throttle.returnRate = 0;
        p->throttle.hold = 0x28000;
        if (p->wallSensor) dropCollider(&p->wallSensor);
        blowUp(p, &at<Blast>(0x75b23));
        return;
    }

    if (p->state & 0xff) return;
    if (p->controls->step) call(p->controls->step, p->controls);
    if (p->weapons->step) call(p->weapons->step, p->weapons);
    if (stage == 1) followCanyon(p);
}

namespace {

// The ship may go as far as the nearer of two opposite walls, less a margin.
void setRoom(const TrackShape* s) {
    scenery->view->halfWidth = std::min(-s->left, s->right) - 0x280;
    scenery->view->halfHeight = std::min(-s->top, s->bottom) - 0x100;
}

// Sends the camera to the near end of a piece of the canyon.
void headFor(const Track* t) {
    theCamera->nextMiddle = {t->pos.x, t->pos.y, t->pos.z + t->shape->from};
    theCamera->turning &= ~1;
    setRoom(t->shape);
}

void enterTrack(Player* p) {
    Track* t = p->track;
    if ((t->flags & 3) == 1) {  // a fork: keep to its middle until the ship has chosen
        p->trackFlags = Player::AtFork;
        theCamera->turning |= 1;
        theCamera->sideways = theCamera->upwards = 0;
        theCamera->nextMiddle = t->pos;
        setRoom(t->shape);
        return;
    }

    theCamera->turning &= ~1;
    p->trackFlags = 0;
    if (addressOf(t) == LastTrack) canyonPassed = true;
    if (Track* next = t->next[0] ? t->next[0] : t->next[1])
        headFor(next);
    else {  // a dead end
        Collider* hull = p->object->colliders;
        hull->flagBytes[3] |= 0x80;
        hull->health = 0;
    }
}

// Past the first half of a fork the ship takes a branch once it is a quarter of the way over to it.
void chooseBranch(Player* p) {
    const Track* fork = p->track;
    const Vec& where = p->object->world;
    if (fork->pos.z + fork->shape->from / 2 > where.z) return;

    i32 across = where.x - fork->pos.x;
    bool left = across < 0;
    const Track* branch = fork->next[left ? 0 : 1];
    wayNotTaken = fork->next[left ? 1 : 0];
    i32 distance = branch->pos.x - fork->pos.x;
    if (left ? across * 4 > distance : across * 4 < distance) return;

    p->trackFlags &= ~u32(Player::AtFork);
    headFor(branch);
    wentLeft = left;
}

}  // namespace

void followCanyon(Player* p) {
    // followPiece() moves `track` on to the piece the ship is in and tells whether that is a new one.
    if ((p->trackFlags & Player::NewTrack) || followPiece(&p->track, &p->object->world)) {
        if (p->track) enterTrack(p);
    } else if (p->trackFlags & Player::AtFork)
        chooseBranch(p);
}

void readInput(u32* input) {
    u32 buttons = readMouse(&mouseX, &mouseY);
    i32 x = mouseX - MouseCentreX, y = mouseY - MouseCentreY;
    placeMouse(MouseCentreX, MouseCentreY);

    u32 in = 0;
    if (x > 1) in |= MouseRight;
    if (x < -1) in |= MouseLeft;
    if (y > 1) in |= MouseDown;
    if (y < -1) in |= MouseUp;
    if (buttons & 1) in |= FireButton;
    if (buttons & 2) in |= SecondButton;
    *input = in;
}

Controls* makeControls(Player* p, ShipSteering* steering, u32* input) {
    Controls* c = static_cast<Controls*>(newBehaviour(StepControls, u32(sizeof(Controls)), 0));
    copyName(c->name, 0x7168f);
    c->owner = p;
    c->input = input;
    c->steering = steering;

    memcpy(steering, &defaultSteering, sizeof(ShipSteering));
    if (stage == 0) {
        steering->pitchRate = 0x2000;
        steering->pitchReturn = 0x1555;
        steering->rollRate = 0x2000;
        steering->rollReturn = 0xfa4;
        steering->slideAcross = 0x18;
        steering->slideUp = 0x10;
    } else if (stage == 1) {
        steering->pitchRate = 0x18e3;
        steering->pitchReturn = 0x11c7;
        steering->rollRate = 0x2000;
        steering->rollReturn = 0x11c7;
        steering->slideAcross = 0x18;
        steering->slideUp = 0x10;
    }
    return c;
}

void stepControls(Controls* c) {
    steer(&c->unused, c->owner->object, c->steering, *c->input);
    drive(&c->unused, c->owner->object);
}

void steer(i32*, Object* o, ShipSteering* s, u32 input) {
    const Throttle& throttle = static_cast<Player*>(o->behaviour.get())->throttle;
    if (shipLost) input = 0;
    i32 speed = steeringSpeed(throttle.flags & Throttle::FullSteering ? NormalSpeed : throttle.speed);

    auto step = [speed](i32 rate) { return perFrame(rate * speed / NormalSpeed); };
    auto turn = [&](i32& angle, i32 rate, i32 limit) {
        angle += step(rate);
        angle = angle < 0 ? std::max(angle, -limit) : std::min(angle, limit);
    };
    auto level = [&](i32& angle, i32 rate) {
        if (angle < 0)
            angle = std::min(angle + step(rate), 0);
        else
            angle = std::max(angle - step(rate), 0);
    };

    if (input & MouseDown)
        turn(o->angle.x, s->pitchRate, s->maxPitch);
    else if (input & MouseUp)
        turn(o->angle.x, -s->pitchRate, s->maxPitch);
    else
        level(o->angle.x, s->pitchReturn);

    if (input & MouseLeft)
        turn(o->angle.z, -s->rollRate, s->maxRoll);
    else if (input & MouseRight)
        turn(o->angle.z, s->rollRate, s->maxRoll);
    else
        level(o->angle.z, s->rollReturn);

    o->angle.y = o->angle.z;  // it turns as far as it leans
    matrixChanged(o);
}

void drive(i32*, Object* o) {
    Player* p = static_cast<Player*>(o->behaviour.get());
    Motion* m = o->motion;
    Collider* hull = o->colliders;
    const ShipSteering* s = p->controls->steering;

    // Without engine and wind there remains what hits have given the ship. That is slowed down.
    subtract(m->speed, p->drive);
    subtract(m->speed, p->wind);
    if (m->speed.x * m->speed.x + m->speed.y * m->speed.y + m->speed.z * m->speed.z < 0x64000) {
        m->speed = {0, 0, 0};
        m->accel = {0, 0, 0};
    } else {
        auto brake = [](i32 v) { return (v * -8) >> 1; };
        m->accel = {brake(m->speed.x), brake(m->speed.y), brake(m->speed.z)};
    }
    if (hull->flagBytes[2] & 2) {
        Vec& b = blow(hull);
        subtract(m->accel, {(b.x * 20) >> 1, (b.y * 20) >> 1, (b.z * 20) >> 1});
        hull->flagBytes[2] &= 0xfc;
        b = {0, 0, 0};
    }

    stepThrottle(&p->throttle);
    currentMatrix = worldMatrix(o);
    const Matrix& matrix = *currentMatrix;
    i32 forward = shipLost ? 0 : p->throttle.speed * 0x2800 / NormalSpeed;
    p->drive = {(forward * matrix.m[0][2]) >> 15, (forward * matrix.m[1][2]) >> 15, (forward * matrix.m[2][2]) >> 15};

    i32 across = (o->angle.y * s->slideAcross) >> 4;
    i32 up = (o->angle.x * s->slideUp) >> 4;
    if (!(p->throttle.flags & Throttle::FullSteering)) {
        i32 speed = steeringSpeed(p->throttle.speed);
        across = speed * across / NormalSpeed;
        up = speed * up / NormalSpeed;
    }
    p->drive.x += across;
    p->drive.y -= up;

    if (stage == 1) {
        blowWind(o, &p->wind);
        add(m->speed, p->wind);
    }
    add(m->speed, p->drive);
    p->forwardSpeed = forward;
}

// High up in the canyon a wind shakes the ship and presses it down, the more the higher it flies (y points down).
void blowWind(Object* o, Vec* wind) {
    i32 height = std::clamp(-0x640 - o->world.y, 0, 0x3c0);
    
    auto gust = [](i32 strength) { return (((random() & 0xfff) * strength) >> 12) + strength; };

    windPhaseX += perFrame(0x4000);
    i32 x = sine(windPhaseX);
    windPhaseZ += perFrame(0x5555);
    i32 z = sine(windPhaseZ);
    wind->x = (height * (x * gust(0x3c0) / 128)) >> 15;
    wind->y = height * 0x300 / 128;
    wind->z = (height * (z * gust(0x140) / 128)) >> 15;
}

i32 stepThrottle(Throttle* t) {
    if (!(t->flags & Throttle::On)) return t->speed;

    auto reachTarget = [t](i32 rate) {
        if (t->speed < t->target)
            t->speed = std::min(t->speed + perFrame(rate), t->target);
        else
            t->speed = std::max(t->speed - perFrame(rate), t->target);
        return t->speed == t->target;
    };
    auto enter = [t](u32 phase) { t->flags = (t->flags & ~u32(Throttle::Phase)) | phase; };

    if ((t->flags & Throttle::Phase) == Throttle::Returning) {
        if (reachTarget(t->returnRate)) t->flags = 0;
        return t->speed;
    }
    if ((t->flags & Throttle::Phase) == Throttle::Changing) {
        if (!reachTarget(t->rate)) return t->speed;
        t->holdUntil = now + t->hold;
        enter(Throttle::Holding);
    }
    if (u32(now) >= u32(t->holdUntil)) {
        t->target = t->rest;
        enter(Throttle::Returning);
    }
    return t->speed;
}

void keepInside(Object* o, i32* unused) {
    *unused = 0;
    const Vec& middle = theCamera->middle;
    const View& view = *scenery->view;

    auto moveX = [o](i32 x) { o->world.x = o->pos.x = x; };
    if (o->world.x <= middle.x - view.halfWidth) moveX(middle.x - view.halfWidth);
    if (o->world.x >= middle.x + view.halfWidth) moveX(middle.x + view.halfWidth);

    auto moveY = [o](i32 y) { o->world.y = o->pos.y = y; };
    if (o->pos.y <= middle.y - view.halfHeight) moveY(middle.y - view.halfHeight);
    if (o->pos.y >= middle.y + view.halfHeight) moveY(middle.y + view.halfHeight);
}

Weapons* makeWeapons(Player* p, Launcher* weapon, u32* input) {
    Weapons* w = static_cast<Weapons*>(newBehaviour(StepWeapons, u32(sizeof(Weapons)), 0));
    copyName(w->name, 0x71695);
    w->owner = p;
    w->input = input;
    w->weapon = weapon;
    w->time = now;
    return w;
}

void stepWeapons(Weapons* w) {
    if (!(*w->input & FireButton) || u32(w->shots) >= w->weapon->maxShots || now - w->time < 0) return;
    Behaviour* shot = call<Behaviour*>(w->weapon->fire, w->owner, 0);
    w->shots++;
    shot->object->liveCount = &w->shots;
    w->time = now + w->weapon->interval;
}

}  // namespace fly

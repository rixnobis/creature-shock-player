// The second mission's enemies: barriers, geysers, laser pods, proximity mines, laser gates, turbo rings, spiders,
// stalactites and stalagmites. The trains, cargo ships and drones are in foes2_convoys.cpp.
#include "foes2.h"

namespace fly {

using namespace foetools;

namespace {

FLY_VAR(SpawnKind, firstKind, 0x79ba4);
FLY_VAR(Ptr<Track>, shotTrack, 0x76ab4);  // the piece of canyon a shot that is made now starts in
FLY_VAR(i32, stageDifficulty, 0x76a18);
FLY_VAR(Matrix, flameTurn, 0xd7058);
FLY_VAR(i32, swings, 0x76a06);  // the angles a loose stalactite swings to, in turns to either side

const SpawnKind& kindOf(const Spawn* place) { return (&firstKind)[place->kind]; }

Vec positionOf(const Vec& origin, const Spawn* place) {
    return origin + Vec{place->x, place->y, place->z};
}

void setCanyonFlags(Object* o) { o->flags |= 0x5000; }

Ptr<Object> makePlaced(const Spawn* place, const Vec& pos) {
    const SpawnKind& kind = kindOf(place);
    Ptr<Object> o = makeFixture(kind.flags & 2, &pos, &place->angle, kind.def);
    addToScene(o);
    return o;
}

// The behaviour of an object that is there already.
template <class T>
T* newFoeFor(Object* o, Fn step, u32 name, u32 state = 0) {
    T* b = newFoe<T>(step, name, state);
    connect(b, o);
    setCanyonFlags(o);
    return b;
}

// The direction of an angle picked at random, and the angle.
void randomDirection(Vec* direction, ShortAngle* angle) {
    angle->x = i16(randomBelow(0x10000) - 0x8000);
    angle->y = i16(randomBelow(0x10000) - 0x8000);
    angle->z = 0;
    Local<Matrix> turn;
    makeRotation(0, angle->x, angle->y, turn.get());
    Local<Vec> v;
    *v = {0, 0, -0x7fff};
    turnBy(v.get(), v.get(), turn.get());
    *direction = *v;
}

// Pulls an object that floats around its home back there, not quite straight. The pull is weak near the home and
// gets weak again far away.
void pullHome(const Vec& home, const Object* o, Motion* m, i32 strength) {
    Local<Vec> way, direction;
    *way = home - o->world;
    i32 distance = lengthOf(*way);
    normalize(way.get(), direction.get());
    i32 stray = distance < 0x280 ? distance : distance > 0x500 ? 0 : 0x500 - distance;
    stray = stray * 0x71c / 0x80;
    i32 pitch = randomBelow(stray + stray) - stray;
    i32 yaw = randomBelow(stray + stray) - stray;
    Local<Matrix> turn;
    makeRotation(0, pitch, yaw, turn.get());
    turnBy(direction.get(), direction.get(), turn.get());
    m->accel = scaled(*direction, strength);
}

// Collider::unknown24[0] is the object of the collider it met.
Ptr<Object> objectMet(const Collider* c) { return Ptr<Object>::at(u32(c->unknown24[0])); }

void changeSpeed(u32 flags, i32 target, i32 slowdown, i32 recovery, i32 hold) {
    Throttle* t = throttleOfPlayer();
    t->flags = flags;
    t->target = target;
    t->rate = slowdown;
    t->returnRate = recovery;
    t->hold = hold;
}

}  // namespace

// What only stands there: goes when the ship has passed.
void stepObstacle(Behaviour* b) {
    if (isBehind(b->object)) finish(b);
}

Object* makeFixture(u8 isSprite, const Vec* pos, const ShortAngle* angle, void* def) {
    Ptr<Object> o = takeObject();
    setName(o->name, 0x71724);
    o->anim.model = static_cast<ModelDef*>(def);
    if (isSprite) {
        startAnimation(&o->anim);
        o->flags = 0;
        o->draw = DrawSprite;
    } else {
        startModelAnimation(&o->anim);
        o->flags = 0x100002;
        o->draw = DrawModel;
    }
    o->world = o->pos = *pos;
    o->worldAngle = o->angle = {angle->x, angle->y, angle->z};
    return o;
}

// ---- Barriers: slide aside when they are shot ----

Behaviour* makeLeftBarrier(const Track* track, const Spawn* place) {
    return makeBarrier(makePlaced(place, positionOf(track->pos, place)), 1);
}

Behaviour* makeRightBarrier(const Track* track, const Spawn* place) {
    return makeBarrier(makePlaced(place, positionOf(track->pos, place)), 2);
}

Behaviour* makeBarrier(Object* o, u32 opens) {
    giveMotion(o, 0x4a);
    Barrier* barrier = newFoeFor<Barrier>(o, address::stepBarrier, 0x7172b);
    barrier->opens = opens;
    giveCollider(o, 0x1611, 0x333, 0x666, &at<Box>(0x7640c));
    addBehaviour(barrier);
    return barrier;
}

void stepBarrier(Barrier* barrier) {
    enum { Closed, ToLeft = 3, ToRight, Open };
    constexpr i32 Way = 0x1a00, Speed = 0x1180;
    Ptr<Object> o = barrier->object;
    Ptr<Motion> m = o->motion;
    Ptr<Collider> c = o->colliders;
    bool passed = isBehind(o);
    if (passed) finish(barrier);
    if ((c->flagBytes[2] & Touched) && objectMet(c).a == ship.a) c->damage = 0;  // it hurts the ship only once
    if (passed) return;

    switch (barrier->state) {
        case Closed:
            if (isHit(c)) {
                c->flagBytes[2] &= ~AnyHit;
                bool left = barrier->opens & 1;
                m->speed.x = left ? -Speed : Speed;
                barrier->end = o->pos.x + (left ? -Way : Way);
                barrier->state = left ? ToLeft : ToRight;
            }
            break;
        case ToLeft:
        case ToRight:
            if (barrier->state == ToLeft ? o->pos.x < barrier->end : o->pos.x > barrier->end) {
                m->speed.x = 0;
                o->pos.x = barrier->end;
                barrier->state = Open;
            }
            break;
    }
}

// ---- Geysers ----

Behaviour* makeGeyser(const Track* track, const Spawn* place) {
    Ptr<Object> o = makePlaced(place, positionOf(track->pos, place));
    Geyser* geyser = newFoeFor<Geyser>(o, address::stepGeyser, 0x71733);
    giveCollider(o, 0x1611, 0x51, 0x51);
    addBehaviour(geyser);
    return geyser;
}

void stepGeyser(Geyser* geyser) {
    enum { New, Quiet, Spitting };
    Ptr<Object> o = geyser->object;
    Ptr<Collider> c = o->colliders;
    bool dead = isBehind(o);
    if (dead) finish(geyser);
    if (isDestroyed(c)) {
        burstInCanyon(geyser);
        finish(geyser);
        dead = true;
    }
    if (dead) return;

    switch (geyser->state) {
        case New:
            geyser->time = now + randomBelow(0x8000) + 0xc000;
            geyser->state = Quiet;
            geyser->pause = randomBelow(0x4000) + 0x2000;
            geyser->burst = randomBelow(0x8000) + 0x14000;
            geyser->period = 1;
            geyser->counter = 0;
            geyser->unknown30 = 0;
            geyser->unknown34 = 8;
            break;
        case Quiet:
            if (!isPast(geyser->time)) break;
            geyser->state = Spitting;
            geyser->time = now + geyser->burst;
            geyser->counter = 0;
            [[fallthrough]];
        case Spitting:
            if (isPast(geyser->time)) {
                geyser->state = Quiet;
                geyser->time = now + geyser->pause;
            } else if (--geyser->counter <= 0) {
                geyser->counter = geyser->period;
                spitFlame(geyser);
            }
            break;
    }
}

// A little in front of a point that is fixed to the object.
static Vec muzzleOf(Object* o, u32 point) {
    Local<Vec> v;
    turnBy(&at<Vec>(point), v.get(), matrixOf(o));
    *v = *v + o->world;
    v->z += 0x40;
    return *v;
}

Behaviour* spitFlame(Behaviour* geyser) {
    Ptr<Object> o = geyser->object;
    Vec pos = muzzleOf(o, 0x76424);
    Vec angle;
    angle.z = o->worldAngle.z + tableRandom(0x1555) - 0xaaa;
    angle.x = o->worldAngle.x + tableRandom(0x1555) - 0xaaa;
    angle.y = o->worldAngle.y + tableRandom(0x1555) - 0xaaa;
    Behaviour* flame = makeFlame(&pos, &angle, tableRandom(0x2801) + 0x2800);
    addBehaviour(flame);
    return flame;
}

Behaviour* makeFlame(const Vec* pos, const Vec* angle, i32 speed) {
    constexpr u32 Name = 0x7173a;
    Behaviour* flame = newFoe<Behaviour>(address::stepFlame, Name);
    Ptr<Object> o = takeObject();
    setName(o->name, Name);
    connect(flame, o);
    wearSprite(o, &at<SpriteDef>(0x85e00));
    o->pos = *pos;
    Ptr<Motion> m = giveMotion(o, 0x4a);
    Local<Vec> up;
    *up = {0, -speed, 0};
    makeRotation(angle->z, angle->x, angle->y, &flameTurn);
    turnBy(up.get(), &m->speed, &flameTurn);
    o->worldAngle.z = o->angle.z = angle->z - 0x4000;
    giveCollider(o, 0x1211, 0x51, stageDifficulty < 2 ? i32(0.00125 * 0x8000) : i32(0.002 * 0x8000));
    addToScene(o);
    return flame;
}

void stepFlame(Behaviour* flame) {
    if (isBehind(flame->object) || sequenceEnds(flame->object)) finish(flame);
}

// ---- Laser pods ----

Behaviour* makeLaserPod(Track* track, const Spawn* place) {
    Ptr<Object> o = makePlaced(place, positionOf(track->pos, place));
    LaserPod* pod = newFoeFor<LaserPod>(o, address::stepLaserPod, 0x71741);
    o->colliders = takeCollider(o, 0x1610);
    o->colliders->damage = 0x51;
    pod->track = track;
    pod->time = now + tableRandom(0x8001) + 0x8000;
    addBehaviour(pod);
    return pod;
}

void stepLaserPod(LaserPod* pod) {
    enum { Loaded, Empty };
    if (isBehind(pod->object))
        finish(pod);
    else if (pod->state == Loaded && isPast(pod->time)) {
        ejectPodGun(pod, pod->track);
        pod->state = Empty;
    }
}

Behaviour* ejectPodGun(Behaviour* pod, Track* track) {
    Vec pos = muzzleOf(pod->object, 0x76430);
    PodGun* gun = makePodGun(&pos);
    gun->track = track;
    addBehaviour(gun);
    return gun;
}

PodGun* makePodGun(const Vec* pos) {
    constexpr u32 Name = 0x7174a;
    PodGun* gun = newFoe<PodGun>(address::stepPodGun, Name);
    Ptr<Object> o = takeObject();
    setName(o->name, Name);
    connect(gun, o);
    wearSprite(o, &at<SpriteDef>(0x86124));
    o->pos = *pos;
    Ptr<Motion> m = giveMotion(o, 0xca);
    giveCollider(o, 0x1611, 0x333, 0x147)->radius = 0x300;
    startPodGun(gun, o, m);
    addToScene(o);
    return gun;
}

void startPodGun(PodGun* gun, Object* o, Motion* m) {
    m->speed.y = -0x2300;  // up
    m->accel.y = 0x1180;
    gun->closeAt = o->pos.y - 0x300;
    gun->goneAt = o->pos.y + 0x100;
    gun->shot = 0;
    gun->time = now;
}

void stepPodGun(PodGun* gun) {
    enum { Opening, Turning, Closing };
    Ptr<Object> o = gun->object;
    Ptr<Motion> m = o->motion;
    Ptr<Collider> c = o->colliders;
    bool dead = isBehind(o);
    if (dead) finish(gun);
    if (isDestroyed(c)) {
        burstInCanyon(gun);
        finish(gun);
        dead = true;
    }
    if (dead) return;

    switch (gun->state) {
        case Opening:
            if (sequenceEnds(o)) {
                playSequence(o, 1);
                gun->state = Turning;
            }
            break;
        case Turning: {
            bool ended = sequenceEnds(o);
            o->angle.y = i16(o->angle.y - 0xaaa);
            if (m->speed.y > 0x400) m->accel.y = 0;
            if (o->pos.y >= gun->closeAt && ended) {
                playSequence(o, 2);
                gun->state = Closing;
            } else if (isPast(gun->time)) {
                Gun* weapon = &at<Gun>(0x7643c) + gun->shot;
                gun->shot = (gun->shot + 1) & 3;
                shotTrack = gun->track;
                shootWith(gun, weapon);
                shotTrack = nullptr;
                gun->time = now + weapon->interval;
            }
            break;
        }
        case Closing:
            sequenceEnds(o);
            if (o->pos.y >= gun->goneAt) finish(gun);
            break;
    }
}

// ---- Proximity mines ----

Behaviour* makeProximityMine(const Track* track, const Spawn* place) {
    Vec direction;
    ShortAngle angle;
    randomDirection(&direction, &angle);
    Vec home = positionOf(track->pos, place);
    Vec pos = home - scaled(direction, 0x280);
    const SpawnKind& kind = kindOf(place);
    Ptr<Object> o = makeFixture(kind.flags & 2, &pos, &angle, kind.def);
    addToScene(o);
    ProximityMine* mine = newFoeFor<ProximityMine>(o, address::stepProximityMine, 0x7174e);
    mine->home = home;
    o->flags |= 0x40000000;
    mine->trigger = takeCollider(o, 0x1214);
    mine->trigger->damage = 0xa3;
    mine->trigger->radius = u32(radiusOf(o) * 11) >> 2;
    giveCollider(o, 0x1411, 0x199, 0x2000)->radius = 0x300;
    giveMotion(o, 0xca);
    addBehaviour(mine);
    return mine;
}

void stepProximityMine(ProximityMine* mine) {
    Ptr<Object> o = mine->object;
    Ptr<Motion> m = o->motion;
    if (isBehind(o)) {
        freeCollider(&mine->trigger);
        finish(mine);
    } else if (isDestroyed(o->colliders)) {
        burstInCanyon(mine);
        freeCollider(&mine->trigger);
        finish(mine);
    } else if (isHit(mine->trigger)) {
        explosionAt(&o->world, mine->trigger->radius);
        freeCollider(&mine->trigger);
        finish(mine);
    } else if (mine->state == 0)
        pullHome(mine->home, o, m, 0xa00);
}

// ---- Turbo rings: throw the ship forward ----

Behaviour* makeTurboRing(const Track* track, const Spawn* place) {
    Vec direction;
    ShortAngle angle;
    randomDirection(&direction, &angle);
    Vec home = positionOf(track->pos, place);
    home.y -= 0x280;
    Vec pos = home - scaled(direction, 0x300);
    const SpawnKind& kind = kindOf(place);
    Ptr<Object> o = makeFixture(kind.flags & 2, &pos, &angle, kind.def);
    addToScene(o);
    TurboRing* ring = newFoeFor<TurboRing>(o, address::stepTurboRing, 0x71766, 1);
    ring->home = home;
    o->colliders = takeCollider(o, 0x210);
    o->colliders->radius = 0x400;
    giveMotion(o, 0xca);
    addBehaviour(ring);
    return ring;
}

void stepTurboRing(TurboRing* ring) {
    Ptr<Object> o = ring->object;
    Ptr<Motion> m = o->motion;
    Ptr<Collider> c = o->colliders;
    bool passed = isBehind(o);
    if (passed) finish(ring);
    if ((c->flagBytes[2] & Touched) && objectMet(c)->behaviour.a == player.a)
        changeSpeed(9, 0x3000, 0x1000, 0x800, 0x10000);
    if (!passed && ring->state == 1) pullHome(ring->home, o, m, 0x500);
}

// ---- Laser gates: two posts with a beam between them ----

Behaviour* makeLaserGate(Track* track, const Spawn* place) {
    // The other post stands in this piece of the canyon or in one next to it
    u32 wanted = place->kind == 4 ? 5 : 7;
    Track* pieces[] = {track, track->before[1] ? track->before[1] : track->before[0],
                             track->next[0] ? track->next[0] : track->next[1]};
    for (Track* piece : pieces)
        if (auto* other = findSpawn(piece, wanted))
            return connectLaserPosts(&track->pos, place, &piece->pos, other);
    return nullptr;
}

Behaviour* connectLaserPosts(const Vec* origin, const Spawn* place, const Vec* origin2, const Spawn* place2) {
    Vec pos = positionOf(*origin, place);
    LaserPost* post = makeLaserPost(&pos, &place->angle, kindOf(place).def);
    if (!post) return nullptr;
    Vec pos2 = positionOf(*origin2, place2);
    LaserPost* post2 = makeLaserPost(&pos2, &place2->angle, kindOf(place2).def);
    if (!post2) {
        giveObjectBack(post->object);
        return nullptr;
    }
    post->partner = post2;
    post->side = 1;
    post2->partner = post;
    post2->side = 2;
    post->phase = randomBelow(0x1f);
    post->period = 0xccc;
    post->unknown44 = 0x4000;
    post->unknown48 = 0;
    post->lastTime = now;
    post->beam = post2->beam = makeLaserBeam(&pos, &pos2, post);
    return post;
}

LaserPost* makeLaserPost(const Vec* pos, const ShortAngle* angle, void* def) {
    Ptr<Object> o = makeFixture(0, pos, angle, def);
    addToScene(o);
    LaserPost* post = newFoeFor<LaserPost>(o, address::stepLaserPost, 0x7175e);
    o->colliders = takeCollider(o, 0x1610);
    o->colliders->damage = 0x51;
    addBehaviour(post);
    return post;
}

// A rectangle from one post to the other, around the middle.
void setBeamCorners(i16* corners, const Vec* middle, const Vec* from, const Vec* to) {
    constexpr i32 Inside = 0x300, HalfHeight = 0x300;
    auto put = [&](i32 corner, const Vec* post, i32 dx, i32 dy) {
        corners[corner * 3] = i16(post->x - middle->x + dx);
        corners[corner * 3 + 1] = i16(post->y - middle->y + dy);
        corners[corner * 3 + 2] = 0;
    };
    put(0, from, Inside, -HalfHeight);
    put(1, to, -Inside, -HalfHeight);
    put(2, to, -Inside, HalfHeight);
    put(3, from, Inside, HalfHeight);
}

void setBeamBox(i32* sides, const Vec* middle, const Vec* from, const Vec* to) {
    Vec a = *from - *middle;
    *reinterpret_cast<Box*>(sides) = {a.x - 0x300, to->x - middle->x + 0x300, a.y - 0x300,
                                      a.y + 0x300, a.z - 0x280,               a.z + 0x280};
}

FLY_VAR(BeamModel, beamModel, 0x8686a);
constexpr i32 BeamPictureCount = 4;
static Ptr<TextureSet>* beamPictures() { return &at<Ptr<TextureSet>>(0xe1f3c); }

void listBeamPictures() {
    for (i32 i = 0; i < BeamPictureCount; i++) beamPictures()[i] = beamModel.def.textures + i;
}

Object* makeLaserBeam(const Vec* from, const Vec* to, LaserPost* post) {
    const ShortAngle straight = {0, 0, 0};
    const Mesh& mesh = beamModel.def.meshes->detail[0];
    Vec middle = {from->x + (to->x - from->x) / 2, from->y + (to->y - from->y) / 2, from->z + 1};
    setBeamCorners(mesh.vertices, &middle, from, to);
    setBeamBox(&beamModel.box.left, &middle, from, to);
    beamModel.def.radius = beamModel.def.hitRadius = magnitude(to->x - from->x);
    listBeamPictures();
    cyclePictures(beamPictures(), &mesh.quads->texture, BeamPictureCount);
    post->corners = mesh.vertices;
    post->model = &beamModel;
    Ptr<Object> beam = makeFixture(0, &middle, &straight, &beamModel);
    addToScene(beam);
    setCanyonFlags(beam);
    beam->colliders = takeCollider(beam, 0x1210, &beamModel.box);
    beam->colliders->damage = 0x147;
    return beam;
}

void stepLaserPost(LaserPost* post) {
    Ptr<Object> o = post->object;
    if (isBehind(o)) {
        finish(post->partner);
        giveObjectBack(post->beam);
        finish(post);
        return;
    }
    if (!(post->side & 1) || post->state != 0) return;

    // The beam gets brighter and darker
    i32 steps = (now - post->lastTime) / post->period;
    post->phase = (post->phase + steps) & 0x1f;
    post->lastTime += steps * post->period;
    Ptr<Object> beam = post->beam;
    beam->flags2 = magnitude(post->phase - 0x10) | 0x20;
    // All beams are one model: it takes the shape of the one at hand
    const Vec* to = &post->partner->object->world;
    setBeamCorners(post->corners, &beam->world, &o->world, to);
    setBeamBox(&post->model->box.left, &beam->world, &o->world, to);

    Ptr<Collider> c = beam->colliders;
    c->damage = 0x147;
    if (c->flagBytes[2] & Touched) {
        c->damage = 0;
        if (objectMet(c)->behaviour.a == player.a) changeSpeed(0x11, 0x809, 0x1000, 0x2000, 0x10000);
    }
}

// ---- Spiders ----

Behaviour* makeSpider(Track* track, const Spawn* place) {
    // On a wall; the canyon has two widths
    const Vec& wall = at<Vec>(track->flags & 0x40 ? 0x76946 : 0x76952);
    Vec pos = positionOf(track->pos, place) + Vec{place->x < 0 ? wall.x : -wall.x, wall.y, wall.z};
    Ptr<Object> o = makePlaced(place, pos);
    Spider* spider = newFoeFor<Spider>(o, address::stepSpider, 0x7177b);
    spider->onLeft = place->x <= 0;
    if (!spider->onLeft) o->flags2 |= 0x40;  // mirrored
    giveCollider(o, 0x1611, 0x199, 0x199);
    spider->track = track;
    spider->time = now + 0x8000;
    addBehaviour(spider);
    return spider;
}

void stepSpider(Spider* spider) {
    Ptr<Object> o = spider->object;
    Ptr<Collider> c = o->colliders;
    bool dead = isBehind(o);
    if (dead) finish(spider);
    if (isDestroyed(c)) {
        burstInCanyon(spider);
        finish(spider);
        dead = true;
    }
    if (dead || spider->state != 0 || !isPast(spider->time)) return;
    Gun* gun = &at<Gun>(spider->onLeft ? 0x7695e : 0x7698e);
    shotTrack = spider->track;
    shootWith(spider, gun);
    shotTrack = nullptr;
    spider->time = now + gun->interval;
}

// ---- Stalactites: shake loose and fall ----

Behaviour* makeStalactite(const Track* track, const Spawn* place) {
    const SpawnKind& kind = kindOf(place);
    const ShortAngle* angle = &at<ShortAngle>(0x769ca);
    Vec pos = positionOf(track->pos, place);

    // The part that falls hangs on the root
    Ptr<Object> tip = makeFixture(kind.flags & 2, &at<Vec>(0x769be), angle, kind.def);
    tip->world = pos;
    Stalactite* falling = newFoeFor<Stalactite>(tip, address::stepStalactite, 0x71782, 1);
    falling->floor = track->shape->bottom - place->y - 0x500;
    giveMotion(tip, 0xda);
    giveCollider(tip, 0x1611, 0x333, 0xcc, &at<Box>(0x769d0));
    playSequence(tip, 1);
    falling->time = now + randomBelow(0xc000) + 0xc000;
    addBehaviour(falling);

    Ptr<Object> top = makeFixture(kind.flags & 2, &pos, angle, kind.def);
    addToScene(top);
    link(&top->children, &tip->node);
    tip->parent = top;
    Stalactite* root = newFoeFor<Stalactite>(top, address::stepStalactite, 0x71789);
    root->isRoot = 1;
    giveMotion(top, 0xca);
    addBehaviour(root);
    return root;
}

static void showSparks(Behaviour* b, Collider* c) {
    for (i32 i = 0; i < 4; i++) attachedSparkFromHit(b);
    c->flagBytes[2] &= ~Touched;
}

void stepStalactite(Stalactite* s) {
    enum { Root, Hanging, Shaking, Falling, Broken };
    constexpr u32 Swings = 4;
    Ptr<Object> o = s->object;
    Ptr<Motion> m = o->motion;
    Ptr<Collider> c = o->colliders;
    if (isBehind(o)) {
        finish(s);
        return;
    }
    if (!s->isRoot && (c->flagBytes[2] & Touched)) showSparks(s, c);

    switch (s->state) {
        case Hanging:
            if (!isPast(s->time) && !isDestroyed(c)) break;
            s->swing = 0;
            s->swingSpeed = swings > 0 ? 0x5555 : -0x5555;
            s->state = Shaking;
            [[fallthrough]];
        case Shaking: {
            i32 end = (&swings)[s->swing];
            i32 turn = (s->swingSpeed * frameTime) >> 15;
            bool there;
            if (s->swing & 1) {
                o->angle.z -= turn;
                there = o->angle.z <= end;
            } else {
                o->angle.z += turn;
                there = o->angle.z >= end;
            }
            if (there) {
                o->angle.z = end + end - o->angle.z;
                s->swing++;
            }
            if (s->swing >= Swings) {
                o->angle.z = 0;
                m->accel.y = 0x780;
                s->state = Falling;
            }
            break;
        }
        case Falling:
            if (o->pos.y > s->floor) {
                o->pos.y = s->floor;
                m->accel.y = m->speed.y = 0;
                playSequence(o, 2);
                s->state = Broken;
            }
            break;
        case Broken: sequenceEnds(o); break;
    }
}

Behaviour* makeStalagmite(const Track* track, const Spawn* place) {
    const SpawnKind& kind = kindOf(place);
    Vec pos = positionOf(track->pos, place);
    Ptr<Object> o = makeFixture(kind.flags & 2, &pos, &at<ShortAngle>(0x769e8), kind.def);
    Behaviour* b = newFoeFor<Behaviour>(o, address::stepObstacle, 0x71794);
    giveCollider(o, 0x1611, 0x333, 0xcc, &at<Box>(0x769ee));
    addBehaviour(b);
    addToScene(o);
    return b;
}

// Nothing in the game uses it.
void stepSparkingObstacle(Behaviour* b) {
    Ptr<Object> o = b->object;
    Ptr<Collider> c = o->colliders;
    if (isBehind(o))
        finish(b);
    else if (c->flagBytes[2] & Touched)
        showSparks(b, c);
}

}  // namespace fly

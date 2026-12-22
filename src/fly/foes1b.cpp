// Enemies of the first mission: the strands of the nets, iris, starfish, jellyfish with their mines and webs, the boss.
#include "foes1b.h"

namespace fly {

using namespace foetools;

namespace {

constexpr i32 TwoSeconds = 0x10000;

Behaviour* addToMission(Behaviour* b) {
    addToScene(b->object);
    addBehaviour(b);
    return b;
}

void resetSize(Object* o) { call(Fn{0x2a996}, o); }

// A new enemy with its sprite.
template <class T>
T* newSpriteFoe(Fn step, u32 name, u32 sprite) {
    T* b = newFoe<T>(step, name);
    Ptr<Object> o = takeObject();
    setName(o->name, name);
    connect(b, o);
    wearSprite(o, &at<SpriteDef>(sprite));
    resetSize(o);
    return b;
}

void wearModel(Object* o, ModelDef* def) {
    o->flags = ModelFlags;
    o->draw = DrawModel;
    o->anim.model = def;
    call(Fn{0x2a2ab}, &o->anim);
    resetSize(o);
}

// The corners of a model that is stretched to the length it needs.
i16* cornersOf(const Object* o) { return o->anim.model->meshes->detail[0].vertices; }

Box* newBox(const Box& box) {
    Box* b = callStack<Box*>(Fn{0x1a0f4}, u32(sizeof(Box)));
    *b = box;
    return b;
}

bool hasEnded(const Motion* m) { return m->flagBytes[1] & AnimationEnded; }
void clearEnded(Motion* m) { m->flagBytes[1] &= ~AnimationEnded; }

// A shot that does not destroy the enemy makes it flash.
void flashIfHit(Object* o, Collider* c) {
    if (!isHit(c)) return;
    c->flagBytes[2] &= ~AnyHit;
    o->flagBytes[3] |= HitFlash;
}

bool burstIfDestroyed(Behaviour* b, const Collider* c) {
    if (!isDestroyed(c)) return false;
    burst(b);
    finish(b);
    return true;
}

}  // namespace

// ---- Nets ----

FLY_VAR(Vec, strandAngle, 0x754f0);

Behaviour* makeStrand(Net* net, Behaviour* from, Behaviour* to) {
    constexpr u32 Name = 0x716ee;
    Strand* s = newFoe<Strand>(Fn{0x3462e}, Name);
    Ptr<Object> o = takeObject();
    setName(o->name, Name);
    connect(s, o);
    wearModel(o, call<ModelDef*>(Fn{0x2b5f9}, &at<ModelDef>(0x84618)));  // a copy, for its corners move
    o->pos = {0, 0, 0x40};
    o->angle = strandAngle;
    giveMotion(o, 0x112);
    giveCollider(o, 0x1211, 0x199, 0x51, newBox({-0x20, 0x20, -0x20, 0x20, 0, 0}));
    s->net = net;
    s->from = from;
    s->to = to;
    net->strands++;
    attach(s, from);
    return s;
}

static void setReach(Strand* s, Collider* c, i32 reach) {
    s->reach = reach;
    c->radius = reach;
    static_cast<Box*>(c->shape.get())->back = reach;
    i16* corners = cornersOf(s->object);
    corners[8] = corners[5] = i16(reach);
}

void stepStrand(Strand* s) {
    enum { Waiting, Growing, Tied };
    // What the net and its knots tell each other, in flagBytes[1]
    enum { Go = 1, Cut = 2, StrandArrived = 2, StrandLost = 4 };
    Ptr<Object> o = s->object;
    Ptr<Motion> m = o->motion;
    Ptr<Collider> c = o->colliders;
    Ptr<Net> net = s->net;
    u8& orders = reinterpret_cast<u8*>(&s->flags)[1];
    u8& fromOrders = reinterpret_cast<u8*>(&s->from->flags)[1];

    bool cut = isGone(s->from) || isGone(s->to);
    if (!cut && (orders & Cut)) {
        orders &= ~Cut;
        cut = true;
    }
    if (cut) {
        net->strands--;
        if (s->state == Tied) net->connected--;
        call(Fn{0x2b82c}, o->anim.model);
        finish(s);
        return;
    }

    // Turn towards the other knot
    Local<Vec> way;
    *way = s->to->object->world - s->from->object->world;
    call(Fn{0x295a8}, way.get(), way.get(), matrixOf(o->parent));
    m->turn.y = angleOf(way->x, way->z) - o->angle.y;
    m->turn.x = -angleOf(way->y, rootOf(way->z * way->z + way->x * way->x)) - o->angle.x;
    s->distance = lengthOf(*way);

    switch (s->state) {
        case Waiting:
            if (orders & Go) {
                orders &= ~Go;
                s->state = Growing;
            }
            break;
        case Growing:
            if (isDestroyed(c)) {
                clearHits(c);
                setReach(s, c, 0);
            }
            setReach(s, c, s->reach + min(((s->distance - s->reach) << 7) / 0x80, 0xc0));
            if (s->reach >= s->distance) {
                fromOrders |= StrandArrived;
                net->connected++;
                s->unknown18 = 1;
                s->state = Tied;
            }
            break;
        case Tied:
            if (s->distance - s->reach <= 0x100 && !isDestroyed(c)) {
                setReach(s, c, s->distance);
                break;
            }
            clearHits(c);
            fromOrders |= StrandLost;
            net->connected--;
            setReach(s, c, 0);
            s->unknown18 = 0;
            s->state = Waiting;
            break;
    }
}

// ---- Iris: comes near, opens, shoots and leaves ----

Behaviour* spawnIris() {
    Vec pos;
    pos.x = tableRandom(0x1e01) - 0xf00;
    pos.y = tableRandom(0x1e01) - 0xf00;
    pos.z = 0x4b00;
    i32 brakeDistance = tableRandom(0xa01) + 0x3c00;
    i32 speed = tableRandom(0xf01) + 0xf00;
    i32 yaw = tableRandom(0xe39) + 0x78e4;
    i32 pitch = tableRandom(0xe39) - 0x71c;
    return makeIris(&pos, pitch, yaw, speed, brakeDistance);
}

Behaviour* makeIris(const Vec* pos, i32 pitch, i32 yaw, i32 speed, i32 brakeDistance) {
    Iris* iris = newSpriteFoe<Iris>(Fn{0x34c4f}, 0x716f5, 0x84b90);
    iris->brakeDistance = brakeDistance;
    Ptr<Object> o = iris->object;
    o->pos = {pos->x, pos->y, camera.z + pos->z};
    o->angle = {pitch, yaw, 0};
    Ptr<Motion> m = giveMotion(o, 0x4fa);
    m->ownSpeed.z = speed;
    giveCollider(o, 0x1f31, 0xa3, 0x199);
    return addToMission(iris);
}

void stepIris(Iris* iris) {
    enum { Coming, Braking, Opening, Leaving };
    Ptr<Object> o = iris->object;
    Ptr<Motion> m = o->motion;
    Ptr<Collider> c = o->colliders;
    if (o->world.z < camera.z) {
        finish(iris);
        return;
    }
    if (isHit(c)) c->flagBytes[2] &= ~AnyHit;
    if (burstIfDestroyed(iris, c)) return;

    switch (iris->state) {
        case Coming:
            if (ahead(o) <= iris->brakeDistance) {
                m->accel.z = -0xc80;
                iris->state = Braking;
            }
            break;
        case Braking:
            if (m->ownSpeed.z <= 0) {
                m->accel.z = 0;
                playSequence(o, 1);
                iris->state = Opening;
            }
            break;
        case Opening:
            if (hasEnded(m)) {
                shootWith(iris, &at<Gun>(0x76064));
                o->angle = {0, 0, 0};
                m->accel.z = 0x3200;
                playSequence(o, 2);
                iris->state = Leaving;
            }
            break;
        case Leaving:
            if (m->ownSpeed.z > 0x6400) m->accel.z = 0;
            if (ahead(o) > 0xc800) finish(iris);
            break;
    }
}

// ---- Starfish: cannot be hurt while it is closed ----

Behaviour* spawnStarfish() {
    Vec pos;
    pos.x = tableRandom(0x3201) - 0x1900;
    pos.y = tableRandom(0x3201) - 0x1900;
    pos.z = 0xaf00;
    i32 speed = tableRandom(0xc81) + 0x1900;
    i32 delay = tableRandom(0x8001) + 0x4000;
    i32 rest = tableRandom(0x6001) + 0x6000;
    return makeStarfish(&pos, speed, delay, rest);
}

Behaviour* makeStarfish(const Vec* pos, i32 speed, i32 delay, i32 rest) {
    Starfish* fish = newSpriteFoe<Starfish>(Fn{0x35056}, 0x716fa, 0x87bd0);
    Ptr<Object> o = fish->object;
    o->pos = {pos->x, pos->y, camera.z + pos->z};
    o->angle = {0, 0x8000, 0};
    Ptr<Motion> m = giveMotion(o, 0x4da);
    m->speed.z = -speed;
    giveCollider(o, 0x1f30, 0x199, 0x199);
    fish->time = now + delay;
    fish->speed = speed;
    fish->rest = rest;
    return addToMission(fish);
}

void stepStarfish(Starfish* fish) {
    enum { Closed, Opening, Open, Closing };
    Ptr<Object> o = fish->object;
    Ptr<Motion> m = o->motion;
    Ptr<Collider> c = o->colliders;
    if (c->flagBytes[2] & 1) {
        o->flagBytes[3] |= HitFlash;
        c->flagBytes[2] &= ~3;
    }
    // A shot throws it back: return to the old speed
    i32 lost = fish->speed + m->speed.z;
    m->accel.z = lost > 0 ? -min((lost << 4) >> 1, 0x3200) : 0;

    switch (fish->state) {
        case Closed:
            if (isPast(fish->time) && ahead(o) > 0x1900 && ahead(o) < 0x4b00) {
                c->flags |= 1;
                playSequence(o, 1);
                fish->state = Opening;
            }
            break;
        case Opening:
            if (hasEnded(m)) {
                clearEnded(m);
                shootWith(fish, &at<Gun>(0x76094));
                m->accel.z = 0xc80;
                fish->time = now + 0x3333;
                fish->state = Open;
            }
            break;
        case Open:
            if (isPast(fish->time)) {
                playSequence(o, 2);
                fish->state = Closing;
            }
            break;
        case Closing:
            if (hasEnded(m)) {
                clearEnded(m);
                c->flags &= ~1;
                fish->time = now + fish->rest;
                fish->state = Closed;
            }
            break;
    }
    bool destroyed = isDestroyed(c);
    if (destroyed) burst(fish);
    if (destroyed || ahead(o) < 0xa00) finish(fish);
}

// ---- Jellyfish: lays rows of mines with webs between them ----

Behaviour* spawnJellyfish() {
    Vec pos;
    pos.x = tableRandom(0x3201) - 0x1900;
    pos.y = tableRandom(0x3201) - 0x1900;
    pos.z = tableRandom(0x1901) + 0x6400;
    i32 roll = tableRandom(9) << 13;  // eighths of a turn
    i32 rows = tableRandom(2) + 3;
    i32 gap = tableRandom(0x501) + 0xa00;
    return makeJellyfish(&pos, roll, rows, gap);
}

Behaviour* makeJellyfish(const Vec* pos, i32 roll, i32 rows, i32 gap) {
    Jellyfish* jelly = newSpriteFoe<Jellyfish>(Fn{0x35578}, 0x71702, 0x84dd0);
    Ptr<Object> o = jelly->object;
    o->angle = {0, 0, roll + 0x8000};
    i32 rowGap = (gap * 0x5a82) >> 15;  // the mines lie on a square grid that stands on a corner
    i32 aside = (rows - 1) * rowGap + 0x2c22;
    const Matrix* t = matrixOf(o);
    o->pos.x = pos->x + ((t->m[0][0] * aside) >> 15);
    o->pos.y = pos->y + ((t->m[1][0] * aside) >> 15);
    o->pos.z = camera.z + ((t->m[2][0] * aside) >> 15) + pos->z;
    Ptr<Motion> m = giveMotion(o, 0x4fa);
    m->ownSpeed.x = -0x1400;
    m->ownSpeed.z = -0x780;
    giveCollider(o, 0x1f50, 0x1000, 0xa3);
    jelly->interval = (rowGap << 15) / 0x1400;
    jelly->first = jelly->last = rows;
    jelly->gap = gap;
    jelly->unknown18 = 1;
    jelly->time = now + TwoSeconds;
    return addToMission(jelly);
}

static void layRow(Jellyfish* jelly) {
    i32 width = jelly->last - jelly->first;
    for (i32 i = jelly->first, column = -width; i <= jelly->last; i++, column += 2)
        jelly->mines[i] = makeJellyMine(jelly, jelly->mines[i], jelly->mines[i + 1], jelly->interval, column,
                                        jelly->gap, width - (magnitude(column) - 1));
    jelly->mines[jelly->last + 1] = nullptr;
}

void stepJellyfish(Jellyfish* jelly) {
    enum { Arriving, Laying, Leaving };
    Ptr<Object> o = jelly->object;
    Ptr<Motion> m = o->motion;
    Ptr<Collider> c = o->colliders;
    flashIfHit(o, c);
    bool destroyed = burstIfDestroyed(jelly, c);
    m->accel.x = -at<i32>(0x760c4 + o->anim.step * 4);  // it swims with the strokes of its animation
    if (destroyed) return;

    switch (jelly->state) {
        case Arriving:
            if (jelly->unknown18) {
                if (!isPast(jelly->time)) return;
                clearEnded(m);
                playSequence(o, 0);
                if (--jelly->unknown18) jelly->time = now + TwoSeconds;
                return;
            }
            if (!hasEnded(m)) return;
            clearEnded(m);
            jelly->state = Laying;
            [[fallthrough]];
        case Laying:
            for (i32 i = jelly->first; i <= jelly->last + 1; i++)
                if (jelly->mines[i] && isGone(jelly->mines[i])) jelly->mines[i] = nullptr;
            if (!isPast(jelly->time)) return;
            jelly->time = now + jelly->interval;
            layRow(jelly);
            // The rows grow to the full width and shrink again
            if (jelly->first > 1)
                jelly->first--;
            else if (jelly->last > 1)
                jelly->last--;
            else {
                playSequence(o, 0);
                jelly->time = now + TwoSeconds;
                jelly->state = Leaving;
            }
            return;
        case Leaving:
            if (isPast(jelly->time) && hasEnded(m)) {
                clearEnded(m);
                playSequence(o, 0);
                jelly->time = now + TwoSeconds;
            }
            if (ahead(o) < 0xf00) finish(jelly);
            return;
    }
}

Behaviour* makeJellyMine(Behaviour* jelly, Behaviour* neighbour, Behaviour* neighbour2, i32 interval, i32 column,
                         i32 gap, i32 strength) {
    JellyMine* mine = newSpriteFoe<JellyMine>(Fn{0x35a89}, 0x71708, 0x84e2c);
    Ptr<Object> o = mine->object;
    o->pos = jelly->object->world;
    o->angle = jelly->object->worldAngle;
    Ptr<Motion> m = giveMotion(o, 0x7a);
    m->ownSpeed.y = (column > 0 ? 1 : column < 0 ? -1 : 0) * 0x1400;
    m->ownSpeed.z = -0x780;
    giveCollider(o, 0x1f51, strength * 0x333, 0x333);
    mine->neighbours[0] = neighbour;
    mine->neighbours[1] = neighbour2;
    mine->gap = gap;
    mine->time = now + magnitude(column) * interval;
    return addToMission(mine);
}

void stepJellyMine(JellyMine* mine) {
    enum { Moving, InPlace };
    Ptr<Object> o = mine->object;
    Ptr<Motion> m = o->motion;
    Ptr<Collider> c = o->colliders;
    flashIfHit(o, c);
    bool destroyed = burstIfDestroyed(mine, c);
    for (auto& n : mine->neighbours)
        if (n && isGone(n)) n = nullptr;
    if (!destroyed) {
        if (mine->state == Moving) {
            if (isPast(mine->time)) {
                m->ownSpeed.y = 0;
                for (i32 side = 0; side < 2; side++)
                    if (mine->neighbours[side]) makeJellyWeb(mine, mine->neighbours[side], side, mine->gap);
                mine->state = InPlace;
            }
        } else if (mine->state == InPlace && ahead(o) < 0x200)
            finish(mine);
    }
    stepParts(mine);
}

FLY_VAR(ModelDef, webModel, 0x851ac);
constexpr i32 WebPictureCount = 5;
static Ptr<TextureSet>* webPictures() { return &at<Ptr<TextureSet>>(0xe1f28); }

void listWebPictures() {
    for (i32 i = 0; i < WebPictureCount; i++) webPictures()[i] = webModel.textures + i;
}

Behaviour* makeJellyWeb(Behaviour* mine, Behaviour* other, i32 side, i32 gap) {
    constexpr u32 Name = 0x7170e;
    JellyWeb* web = newFoe<JellyWeb>(Fn{0x35ed1}, Name);
    Ptr<Object> o = takeObject();
    setName(o->name, Name);
    connect(web, o);
    wearModel(o, &webModel);
    o->pos = {0x16a, side ? 0x16a : -0x16a, 0};
    o->angle = {0, 0, side ? 0x2000 : -0x2000};
    giveMotion(o, 0x112);
    Box* box = newBox({0, 0, -0x140, 0x140, -0x140, 0x140});
    Ptr<Collider> c = giveCollider(o, 0x1211, 0x199, 0x199, box);
    i16* corners = cornersOf(o);
    c->radius = box->right = gap - 0x400;
    corners[6] = corners[3] = i16(box->right);
    web->mine = mine;
    web->other = other;
    listWebPictures();
    cyclePictures(webPictures(), &webModel.meshes->detail[0].quads->texture, WebPictureCount);
    o->flags2 = 0x28;
    attach(web, mine);
    return web;
}

void stepJellyWeb(JellyWeb* web) {
    if (isGone(web->mine) || isGone(web->other)) finish(web);
}

// ---- The boss ----

FLY_VAR(Ptr<Behaviour>, theBoss, 0x75380);
constexpr u32 BossGates = 0x76110, BossGuns = 0x761d8, BossEnd = 0x76238;

Behaviour* spawnBoss() {
    Vec pos = {0, 0x780, 0x14000};
    theBoss = makeBoss(&pos, 0x9600);
    return theBoss;
}

static Ptr<Collider> giveGunCollider(Object* o, i32 x) {
    Ptr<Collider> c = takeCollider(o, 0xf11);
    c->flags |= 8;
    c->offset = {x, 0xa00, 0};
    c->radius = 0x3a2;
    return c;
}

Behaviour* makeBoss(const Vec* pos, i32 distance) {
    Boss* boss = newSpriteFoe<Boss>(Fn{0x3627a}, 0x71713, 0x7b7f0);
    Ptr<Object> o = boss->object;
    o->pos = {pos->x, pos->y, camera.z + pos->z};
    o->angle = {0, 0x8000, 0};
    Ptr<Motion> m = giveMotion(o, 0x5da);
    m->speed.z = -0x2300;
    boss->gunColliders[0] = giveGunCollider(o, -0xa00);
    boss->gunColliders[1] = giveGunCollider(o, 0xa00);
    o->colliders = takeCollider(o, 0x1f10, &at<Box>(0x7b818));
    o->colliders->health = 0x4000;
    boss->distance = distance;
    for (u32 i = 0; i < 5; i++) makeBossGate(boss, &at<BossGateDef>(BossGates) + i);
    boss->time = now;
    link(&backScene, &o->node);
    addBehaviour(boss);
    theBoss = boss;
    scenery->view->halfWidth = 0x1e00;
    scenery->view->halfHeight = 0x1400;
    return boss;
}

static void fireBothGuns(Boss* boss) {
    for (u32 i = 0; i < 2; i++) shootWith(boss, &at<Gun>(BossGuns) + i);
    boss->time = now + 0x2aaa;
}

void stepBoss(Boss* boss) {
    enum { Coming, Fighting };
    Ptr<Object> o = boss->object;
    Ptr<Motion> m = o->motion;
    Ptr<Collider> c = o->colliders;

    if (c->flagBytes[2] & 1) {
        // Both explosions show on the side opposite to their collider's
        Local<Vec> at;
        *at = o->world + Vec{0xa00, 0xa00, 0};
        if (isHit(boss->gunColliders[0])) call(Fn{0x3dc37}, at.get(), 0x400);
        at->x -= 0x1400;
        if (isHit(boss->gunColliders[1])) call(Fn{0x3dc37}, at.get(), 0x400);
    }
    if (isDestroyed(c)) {
        for (auto& gun : boss->gunColliders) {
            o->colliders = gun;
            freeCollider(&o->colliders);
        }
        o->colliders = c;
        // The gates outlive it until the last enemy they let out is gone
        for (Ptr<Behaviour> gate = boss->children; gate;) {
            Ptr<Behaviour> next = Ptr<Behaviour>::at(gate->node.next.a);
            unlink(&gate->node);
            addBehaviour(gate);
            gate = next;
        }
        call(Fn{0x3e3f4}, boss, mem + BossEnd);
        stepParts(boss);
        return;
    }
    clearHits(c);
    for (auto& gun : boss->gunColliders) clearHits(gun);

    if (boss->state == Coming) {
        if (ahead(o) < boss->distance + 0x280) {
            m->speed.z = 0;
            boss->state = Fighting;
            for (Ptr<Node> n = Ptr<Node>::at(boss->children.a); n; n = n->next)
                reinterpret_cast<Behaviour*>(n.get())->flags |= 0x100;
            Ptr<Throttle> t = throttleOfPlayer();
            t->flags = 0x61;
            t->target = 0;
            t->slowdown = 0x1000;
            t->recovery = 0;
            t->hold = 0;
        }
        if (isPast(boss->time)) fireBothGuns(boss);
    } else if (boss->state == Fighting) {
        Vec off = {o->world.x, o->world.y, o->world.z - (camera.z + boss->distance)};
        m->accel = {-(off.x >> 1), -off.y, -(off.z << 4)};
        if (magnitude(m->accel.x) < 0xc80 && isPast(boss->time)) fireBothGuns(boss);
        constexpr i32 Swing = 0x2800;
        if (magnitude(off.x) < Swing) {
            // Swings from side to side: fastest in the middle
            i32 sideways = call<i32>(Fn{0x27fbf}, (off.x << 15) / Swing);
            i32 wanted = (call<i32>(Fn{0x27eb7}, sideways) * Swing) >> 15;
            i32 missing = m->speed.x > 0 ? wanted - m->speed.x : -wanted - m->speed.x;
            m->accel.x += (missing - 0xc80 + randomBelow(0x1900)) << 2;
        }
        o->angle.x = m->speed.y * 0xb6 / 0x280;
        o->angle.y = 0x8000 - m->speed.x * 0xb6 / 0x380;
        o->angle.z = (o->angle.y - 0x8000) >> 1;
    }
    stepParts(boss);
}

Behaviour* makeBossGate(Boss* boss, BossGateDef* def) {
    constexpr u32 Name = 0x71719;
    BossGate* gate = newFoe<BossGate>(Fn{0x36899}, Name);
    Ptr<Object> o = takeObject();
    setName(o->name, Name);
    connect(gate, o);
    SpriteDef* sprite = nullptr;
    switch (def->kind) {
        case BossGateDef::MantaRay:
            sprite = &at<SpriteDef>(0x8697c);
            gate->fullSize = 0xa00;
            break;
        case BossGateDef::Antibody:
            sprite = &at<SpriteDef>(0x7b0c0);
            gate->fullSize = 0x380;
            break;
        case BossGateDef::Kamikaze:
            sprite = &at<SpriteDef>(0x852bc);
            gate->fullSize = 0x500;
            break;
    }
    wearSprite(o, sprite);
    o->pos = def->pos;
    o->angle = def->angle;
    o->colliders = takeCollider(o, 0x1f31);
    o->colliders->health = 0x666;
    gate->boss = boss;
    gate->def = def;
    gate->size = gate->fullSize;
    gate->time = now + 0x12c0000;
    attach(gate, boss);
    return gate;
}

static Behaviour* letOut(BossGate* gate, Object* o) {
    switch (gate->def->kind) {
        case BossGateDef::MantaRay: {
            i32 speed = randomBelow(0x1e00) + 0x2800;
            return callStack<Behaviour*>(Fn{0x32a1e}, &o->world, &o->worldAngle, speed);
        }
        case BossGateDef::Antibody: return callStack<Behaviour*>(Fn{0x332c1}, &o->world, &o->worldAngle);
        case BossGateDef::Kamikaze: return callStack<Behaviour*>(Fn{0x31f73}, &o->world, o->worldAngle.z);
    }
    return nullptr;
}

void stepBossGate(BossGate* gate) {
    enum { Waiting, Ready, Growing, Orphaned };
    Ptr<Object> o = gate->object;
    Ptr<Collider> c = o->colliders;
    if (gate->state != Orphaned && isGone(gate->boss)) {
        gate->size = 0;
        gate->state = Orphaned;
    }
    switch (gate->state) {
        case Waiting:
            if (gate->flags & 0x100) {
                gate->flags &= ~0x100;
                gate->state = Ready;
                gate->time = now + gate->def->firstDelay;
            }
            break;
        case Ready:
            if (isPast(gate->time) && u32(gate->alive) < gate->def->most) {
                gate->size = 0;
                c->health = 0x666;
                if (Behaviour* b = letOut(gate, o)) {
                    gate->alive++;
                    b->object->liveCount = &gate->alive;
                }
                gate->time = now + gate->def->delay;
                gate->state = Growing;
            }
            break;
        case Growing:  // the next enemy
            if (c->flagBytes[2] & Touched) o->flagBytes[3] |= HitFlash;
            if (isDestroyed(c)) {
                burst(gate);
                gate->size = 0;
                c->health = 0x666;
            }
            gate->size += (gate->fullSize << 15) / 0x1e0000;
            if (gate->size >= gate->fullSize) gate->state = Ready;
            break;
        case Orphaned:
            if (gate->alive == 0) finish(gate);
            break;
    }
    call(Fn{0x2a8c1}, o, gate->size);
    c->radius = gate->size;
    clearHits(c);
}

}  // namespace fly

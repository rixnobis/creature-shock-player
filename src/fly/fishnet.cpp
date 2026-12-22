// The fishermen of the first mission. One in the middle and a few around him fly in a slowly turning ring, stretch
// strands of net between them and drift towards the ship.
#include "foes1a_tools.h"

namespace fly {

using namespace foes1a;

template <class T>
using PerKind = T[2];
// Tables with an entry for the man in the middle and one for those on the rim. -1 = no such sequence.
FLY_VAR(PerKind<Ptr<SpriteDef>>, fishermanSprite, 0x76034);
FLY_VAR(PerKind<i32>, fishermanHealth, 0x7603c);  // 0 = cannot be shot
FLY_VAR(PerKind<i32>, flySequence, 0x76044);
FLY_VAR(PerKind<i32>, arriveSequence, 0x7604c);
FLY_VAR(PerKind<i32>, restSequence, 0x76054);
FLY_VAR(PerKind<Ptr<Gun>>, fishermanGun, 0x7605c);

constexpr i32 Radian = 0x28be;       // 16 bits a turn
constexpr i32 NearAngle = 0x16c;     // 2 degrees
constexpr i32 MaxWalkSpeed = 0xa00;  // of a man on his way to his place

static Fisherman* firstMan(const Fishnet* net) { return static_cast<Fisherman*>(net->children.get()); }
static Fisherman* nextMan(const Fisherman* man) { return static_cast<Fisherman*>(nextOf(man)); }

// Gives the men on the rim new places, at equal angles.
void arrangeFishermen(Behaviour* b) {
    Fishnet* net = static_cast<Fishnet*>(b);
    i32 onRim = net->men - 1;
    i32 place = 0;
    for (Fisherman* man = firstMan(net); man; man = nextMan(man)) {
        if (man->flags & 1) continue;
        if (man->kind == Fisherman::Middle)
            man->goalAngle = man->goalDistance = 0;
        else if (man->kind == Fisherman::Rim) {
            place++;
            man->goalAngle = (place << 16) / onRim;
            man->goalDistance = net->radius;
        }
        man->flags |= Go;
    }
}

// Whether a strand belongs between the two: from the rim to the middle, or to the next on the rim. Never true for the
// man in the middle as `from`.
bool areNeighbours(Behaviour* from, Behaviour* to) {
    const Fisherman* a = static_cast<Fisherman*>(from);
    const Fisherman* b = static_cast<Fisherman*>(to);
    if (a == b || a->kind == Fisherman::Middle) return false;
    if (b->kind == Fisherman::Middle) return true;
    return distanceOf(smallAngle(a->goalAngle - b->goalAngle)) < 0x560b;  // 121 degrees
}

Behaviour* addRandomFishnet() {
    Vec place;
    place.x = tableRandom(0xf01) - 0x780;
    place.y = tableRandom(0xf01) - 0x780;
    place.z = 0x7d00;
    i32 radius = tableRandom(0x781) + 0x780;
    i32 roll = tableRandom(0x10001);
    i32 men = tableRandom(1) + 5;
    return addFishnet(&place, roll, men, radius);
}

// `roll` has no effect. `men` are those on the rim.
Behaviour* addFishnet(Vec* place, i32, i32 men, i32 radius) {
    Fishnet* net = create<Fishnet>(Fn{0x33965}, 0x716de, 0x1004);
    Object* o = net->object;
    call(Fn{0x2a8c1}, o, radius + 0x500);
    o->pos = {place->x, place->y, camera.z + place->z};
    o->angle = {0, 0, 0};
    giveMotion(o, 0x37a)->ownSpeed.z = -0x780;
    net->radius = radius;
    addFisherman(net, Fisherman::Middle, 0, 0);
    for (i32 i = 0; i < men; i++) addFisherman(net, Fisherman::Rim, 0, 0);
    arrangeFishermen(net);
    addToWorld(net);
    return net;
}

void stepFishnet(Behaviour* b) {
    enum : u32 { Gathering, Fishing };
    Fishnet* net = static_cast<Fishnet*>(b);
    Object* o = net->object;
    Motion* motion = o->motion;
    if (net->state == Gathering) {
        if (net->ready == net->men) {
            motion->ownSpeed.z = -0x500;
            for (Fisherman* man = firstMan(net); man; man = nextMan(man)) man->flags |= Go;
            net->state = Fishing;
        }
    } else if (net->state == Fishing) {
        if (receive(net, Go)) arrangeFishermen(net);
        // The ring turns while the net is whole, and slows down when a strand is missing.
        i32 onRim = net->men - 1;
        i32 whole = net->men < 4 ? onRim : onRim * 2;
        if (net->tied == whole)
            motion->turnAccel.z = std::min((0xe38 - motion->turn.z) * 3, 0x1555);
        else
            motion->turnAccel.z = -std::min(motion->turn.z * 3, 0x2aaa);
    }
    if (ahead(o) < 0xa00) die(net);
    stepChildren(net);
}

Behaviour* addFisherman(Behaviour* b, i32 kind, i32 angle, i32 distance) {
    Fishnet* net = static_cast<Fishnet*>(b);
    Fisherman* man = create<Fisherman>(Fn{0x33e04}, 0x716e6, EnemyObject);
    Object* o = man->object;
    showSprite(o, fishermanSprite[kind]);
    if (flySequence[kind] != -1) playSequence(o, flySequence[kind]);
    o->pos = origin;
    o->angle = {0, 0, angle};
    giveMotion(o, 0x57a);
    if (fishermanHealth[kind]) {
        Ptr<Collider> c = giveCollider(o, 0x1f11);
        c->health = fishermanHealth[kind];
        c->damage = 0x333;
    } else
        giveCollider(o, 0x1f10)->damage = 0x333;
    man->kind = kind;
    man->goalAngle = angle;
    man->goalDistance = distance;
    man->net = net;
    net->men++;
    man->time = now;
    addChild(net, man);
    return man;
}

// The strand from one man to another, if there is one.
Behaviour* strandBetween(Behaviour* from, Behaviour* to) {
    for (Behaviour* b = from->children; b; b = nextOf(b))
        if (static_cast<NetStrand*>(b)->to == to) return b;
    return nullptr;
}

bool areTied(Behaviour* a, Behaviour* b) { return strandBetween(a, b) || strandBetween(b, a); }

// Flies the man to his place. Returns the angle and the distance that are missing.
static void moveFisherman(Fisherman* man, i32& turn, i32& way) {
    Object* o = man->object;
    Motion* motion = o->motion;
    const Vec& p = o->pos;
    man->angle = call<i32>(Fn{0x28038}, p.x, -p.y);
    man->distance = call<i32>(Fn{0x23f22}, p.x * p.x + p.y * p.y + p.z * p.z);
    turn = smallAngle(man->goalAngle - man->angle);
    way = man->goalDistance - man->distance;
    motion->ownSpeed.y = -clamp(way, -MaxWalkSpeed, MaxWalkSpeed);
    motion->ownSpeed.x = clamp(turn * man->distance / Radian, -MaxWalkSpeed, MaxWalkSpeed);
    motion->turn.z = man->distance ? motion->ownSpeed.x * Radian / man->distance : 0;

    // His feet should point to the middle. While they do not, he turns, and flies slower.
    i32 lean = smallAngle(man->angle - o->angle.z);
    if (distanceOf(lean) <= NearAngle) return;
    i32 cosine = call<i32>(Fn{0x27eb7}, lean);
    // Meant to ask whether he turns the right way already, but it compares the speed itself with 0 or 1.
    if (motion->turn.z == (lean < 0 ? 1 : 0))
        motion->turn.z += lean * 2;
    else
        motion->turn.z = lean * 2;
    motion->ownSpeed.x = (motion->ownSpeed.x * cosine) >> 15;
    motion->ownSpeed.y = (motion->ownSpeed.y * cosine) >> 15;
}

void stepFisherman(Behaviour* b) {
    enum : u32 { Moving, Arriving, Untying, Tying, WaitForStrand, Resting, Mending };
    Fisherman* man = static_cast<Fisherman*>(b);
    Object* o = man->object;
    Collider* c = o->colliders;
    Fishnet* net = man->net;
    const i32 kind = man->kind;
    i32 turn, way;
    moveFisherman(man, turn, way);

    switch (man->state) {
        case Moving:
            if (distanceOf(turn) < NearAngle && distanceOf(way) < 0x100) {
                if (arriveSequence[kind] != -1) playSequence(o, arriveSequence[kind]);
                man->state = Arriving;
            }
            break;
        case Arriving:
            if (arriveSequence[kind] == -1 || (o->motion->flags & AnimationEnded)) {
                man->flags &= ~Go;
                net->ready++;
                if (restSequence[kind] != -1) playSequence(o, restSequence[kind]);
                man->state = Resting;
            }
            break;
        case Untying:  // strands to men who are no neighbours any more
            for (Fisherman* other = firstMan(net); other; other = nextMan(other))
                if (!areNeighbours(man, other))
                    if (Behaviour* strand = strandBetween(man, other)) strand->flags |= Leave;
            man->state = Tying;
            break;
        case Tying: {  // one strand at a time
            Fisherman* other = firstMan(net);
            while (other && !(areNeighbours(man, other) && !areTied(man, other))) other = nextMan(other);
            if (!other)
                man->state = Resting;
            else if (Behaviour* strand = callStack<Behaviour*>(Fn{0x34458}, net, man, other)) {
                strand->flags |= Go;
                man->state = WaitForStrand;
            }
            break;
        }
        case WaitForStrand:
            if (receive(man, Leave)) man->state = Tying;
            break;
        case Resting:
            if (fishermanGun[kind] && isPast(man->time)) {
                fire(man, fishermanGun[kind]);
                man->time = now + randomBelow(0x20000) + 0x8000;
            }
            if (receive(man, Go)) man->state = Untying;
            if (receive(man, StrandTorn))
                for (Behaviour* strand = man->children; strand; strand = nextOf(strand))
                    if (!static_cast<NetStrand*>(strand)->isTied()) {  // out with it again
                        strand->flags |= Go;
                        man->state = Mending;
                        break;
                    }
            break;
        case Mending:
            if (receive(man, Leave)) man->state = Resting;
            break;
    }

    if (isDestroyed(c)) {
        net->flags |= Go;  // the others close the gap
        releaseChildren(man);
        net->men--;
        if (man->state > Arriving) net->ready--;
        explode(man);
        die(man);
    }
    stepChildren(man);
}

}  // namespace fly

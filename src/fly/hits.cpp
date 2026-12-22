// Which objects touch each other or the walls of the canyon, and what that does to them.
//
// Every object that can be hit has a collider in one of four lists. Lists 0 to 2 are tested against each other, list 3
// holds the colliders that are tested against the walls. A hit only leaves marks in the colliders: the objects look at
// their own when it is their turn.
#include "hits.h"

#include <algorithm>
#include <cstdlib>

namespace fly {

namespace {
FLY_VAR(Pool, colliderPool, 0x76a60);
FLY_VAR(Ptr<Node>, colliderLists, 0xe208c);  // the first of four
FLY_VAR(Fn, shapeTests, 0x76a74);            // [kind of a][kind of b], four each
FLY_VAR(WallHit, wallHit, 0xe649c);          // what touchesWalls found

Collider* firstOf(i32 list) { return reinterpret_cast<Collider*>((&colliderLists)[list].get()); }
Collider* after(const Collider* c) { return reinterpret_cast<Collider*>(c->node.next.get()); }

i32& axisOf(Vec& v, int i) { return (&v.x)[i]; }
i32 dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
i32 squareRoot(u32 v) { return call<i32>(Fn{0x23f22}, v); }
void normalize(Vec* v) { call(Fn{0x28dc4}, v, v); }

Vec placeOf(Collider* c) {
    Object* o = c->object;
    Vec v = o->world;
    if (c->offset.x || c->offset.y || c->offset.z) {
        Local<Vec> turned;
        call(Fn{0x29669}, &c->offset, turned.get(), call<Matrix*>(Fn{0x2816d}, o));
        v.x += turned->x;
        v.y += turned->y;
        v.z += turned->z;
    }
    return v;
}

// The offset from a to b along the axes of a.
Vec offsetInA(Contact* c, Matrix* m) {
    Local<Vec> v;
    call(Fn{0x295a8}, &c->offset, v.get(), m);
    return *v;
}

void touch(Collider* c, i32 otherList, Object* other, i32 depth, const Vec& push) {
    c->flags |= TouchedList << otherList;
    HitResult& r = resultOf(c);
    r.other = other;
    r.depth = depth;
    if (!(c->flags & TakesPush)) r.push = push;
}

void damage(const Contact::Side& victim, i32 victimList, Collider* attacker, i32 attackerList) {
    Ptr<Collider> c = victim.collider;
    if (!(c->flags & TakesDamage) || !(attacker->flags & HurtByList << victimList)) return;
    c->flags |= Damaged;
    if (c->flags & ForOwner) {
        c = victim.object->colliders;
        c->flags |= Damaged;
    }
    c->health -= attacker->damage;
    if (c->health < 1) {
        c->health = 0;
        c->flags |= DestroyedByList << attackerList;
        attacker->flags |= DestroyedOfList << victimList;
    }
}

void push(Collider* c, Collider* other, const Contact* contact, int sign) {
    if (!(c->flags & TakesPush) || !(other->flags & GivesPush)) return;
    c->flags |= Pushed;
    Vec& sum = resultOf(c).push;
    sum.x += sign * (contact->normal.x * contact->depth >> 15);
    sum.y += sign * (contact->normal.y * contact->depth >> 15);
    sum.z += sign * (contact->normal.z * contact->depth >> 15);
}
}  // namespace

Collider* addCollider(Object* o, u32 flags, i32 shapeKind, i32 list, void* shape) {
    Collider* c = reinterpret_cast<Collider*>(take(&colliderPool, true));
    if (!c) return nullptr;
    c->flags = flags;
    c->shapeKind = shapeKind;
    c->shape = shape;
    c->object = o;
    if (o) {
        if (shapeKind == BoxShape) {
            const Box* box = static_cast<Box*>(shape);
            i32 x = std::max(-box->left, box->right);
            i32 y = std::max(-box->top, box->bottom);
            i32 z = std::max(-box->front, box->back);  // the two are swapped: too small for most boxes
            c->radius = squareRoot(x * x + y * y + z * z);
        } else
            c->radius = o->anim.def->hitRadius;  // at the same place for sprites and models
    }
    link(&(&colliderLists)[list], &c->node);
    return c;
}

bool dropCollider(Ptr<Collider>* collider) {
    Collider* c = *collider;
    if (!c) return false;
    *collider = nullptr;
    unlink(&c->node);
    return giveBack(&colliderPool, &c->node);
}

// Once a frame.
void findHits() {
    for (i32 a = 0; a < 3; a++) {
        findHitsWithin(a);
        for (i32 b = a + 1; b < 3; b++) findHitsBetween(a, b);
    }
    for (Collider* c = firstOf(3); c; c = after(c))
        if (WallHit* hit = touchesTrack(c)) applyWallHit(c, hit);
}

void findHitsWithin(i32 list) {
    const u32 meets = MeetsList << list;
    for (Collider* a = firstOf(list); a; a = after(a)) {
        if (!(a->flags & meets)) continue;
        for (Collider* b = after(a); b; b = after(b))
            if (b->flags & meets) testPair(a, list, b, list);
    }
}

void findHitsBetween(i32 listA, i32 listB) {
    for (Collider* a = firstOf(listA); a; a = after(a)) {
        if (!(a->flags & MeetsList << listB)) continue;
        for (Collider* b = firstOf(listB); b; b = after(b))
            if (b->flags & MeetsList << listA) testPair(a, listA, b, listB);
    }
}

bool testPair(Collider* a, i32 listA, Collider* b, i32 listB) {
    if (a->shapeKind < b->shapeKind || (a->shapeKind == b->shapeKind && a->radius < b->radius)) {
        std::swap(a, b);
        std::swap(listA, listB);
    }
    auto group = [](Object* o) { return o->flags >> 14 & 3; };
    if (!(a->flags & MeetsGroup << group(b->object)) || !(b->flags & MeetsGroup << group(a->object))) return false;

    Local<Contact> c;
    c->a = {a, a->object, placeOf(a)};
    c->b = {b, b->object, placeOf(b)};
    Vec& offset = c->offset;
    offset = {c->b.at.x - c->a.at.x, c->b.at.y - c->a.at.y, c->b.at.z - c->a.at.z};

    // First the spheres around both.
    const u32 reach = a->radius + b->radius;
    auto beyond = [&](i32 v) { return u32(v < 0 ? -v : v) > reach; };
    if (beyond(offset.x) || beyond(offset.y) || beyond(offset.z)) return false;
    const u32 squared = dot(offset, offset);
    if (reach * reach < squared) return false;
    call(Fn{0x28dc4}, &offset, &c->normal);
    // Meant to be reach - distance. The square root overwrites the register that holds the reach, and what comes out is
    // the distance itself, less 2 when it is odd: spheres push each other harder the less they overlap.
    const i32 distance = squareRoot(squared);
    c->depth = distance - (distance & 1) * 2;

    if (a->shapeKind != Sphere || b->shapeKind != Sphere)
        if (!call<bool>((&shapeTests)[a->shapeKind * 4 + b->shapeKind], c.get())) return false;
    applyHit(c.get(), listA, listB);
    return true;
}

bool touchesAlways(Contact*) { return true; }

// A sphere against a box. The normal and the depth stay those of the spheres.
bool touchesBox(Contact* c) {
    const Box* box = static_cast<Box*>(c->a.collider->shape.get());
    const i32 radius = c->b.collider->radius;
    Vec at = offsetInA(c, call<Matrix*>(Fn{0x2816d}, c->a.object));

    i32 outside[3];  // distances from the sides of the box, only those above 0
    int count = 0;
    for (int i = 0; i < 3; i++) {
        const i32 low = (&box->left)[2 * i], high = (&box->left)[2 * i + 1], v = axisOf(at, i);
        if (v > 0 ? v - radius > high : v + radius < low) return false;
        const i32 distance = v > 0 ? v - high : low - v;
        if (distance > 0) outside[count++] = distance;
    }
    if (count < 2) return true;
    if (count == 2) return squareRoot(radius * radius - outside[0] * outside[0]) > outside[1];
    // At a corner the radius is not squared. The root is that of a number below 0, read as a very large one: a hit.
    return squareRoot(radius - outside[0] * outside[0] - outside[1] * outside[1]) > outside[2];
}

// A sphere against a cylinder, from the outside or from the inside.
bool touchesCylinder(Contact* c) {
    const Cylinder* shape = static_cast<Cylinder*>(c->a.collider->shape.get());
    const i32 radius = c->b.collider->radius;
    Matrix* m = call<Matrix*>(Fn{0x2816d}, c->a.object);
    Vec at = offsetInA(c, m);
    const i32 reach = shape->radius + radius;
    Local<Vec> normal;
    i32 depth = 0;

    if (shape->axis < 3) {
        const i32 along = axisOf(at, shape->axis);
        Vec across = at;
        axisOf(across, shape->axis) = 0;
        const i32 squared = dot(across, across);
        if (shape->radius < 0) {
            if (reach * reach > squared) return false;
            *normal = {-across.x, -across.y, -across.z};
            normalize(normal.get());
            depth = squareRoot(squared) - reach;
        } else {
            if (reach * reach < squared || along + radius < shape->from || along - radius > shape->to) return false;
            // Between the ends the normal is that of the far end, not of the round side.
            if (along < shape->from) {
                axisOf(*normal, shape->axis) = -0x7fff;
                depth = along + radius - shape->from;
            } else if (along < shape->to) {
                axisOf(*normal, shape->axis) = 0x7fff;
                depth = shape->to + radius - along;
            } else {
                *normal = across;
                normalize(normal.get());
                depth = squareRoot(squared) - reach;
            }
        }
    }
    call(Fn{0x29669}, normal.get(), &c->normal, m);
    c->depth = depth;
    return true;
}

void applyHit(Contact* c, i32 listA, i32 listB) {
    Collider *a = c->a.collider, *b = c->b.collider;
    const Vec n = c->normal;
    touch(a, listB, c->b.object, c->depth, {-n.x, -n.y, -n.z});
    touch(b, listA, c->a.object, c->depth, n);
    damage(c->a, listA, b, listB);
    push(a, b, c, 1);
    damage(c->b, listB, a, listA);
    push(b, a, c, -1);
}

void applyWallHit(Collider* c, WallHit* hit) {
    Object* o = c->object;
    c->flags |= HitWall;
    if (c->flags & TakesDamage) {
        c->flags |= Damaged;
        c->health = std::abs(hit->speed) * 0xf5 >> 15;  // here it is the damage done by the wall
        if (Collider* own = o->colliders) {
            own->health -= c->health;
            if (own->health < 1) {
                own->health = 0;
                own->flags |= DestroyedByList << 3;
            }
        }
    }
    if (!(c->flags & ForOwner)) return;

    // Out of the wall, and away from it three times as fast as it came.
    const Vec& n = hit->normal;
    o->pos.x += hit->depth * n.x >> 15;
    o->pos.y += hit->depth * n.y >> 15;
    o->pos.z += hit->depth * n.z >> 15;
    Ptr<Motion> m = o->motion;
    const i32 towards = dot(n, m->speed) >> 15;
    Local<Vec> change;
    *change = {n.x * towards >> 13, n.y * towards >> 13, n.z * towards >> 13};
    Vec* speed = &m->speed;
    if (m->flags & 0x20) {
        call(Fn{0x295a8}, change.get(), change.get(), call<Matrix*>(Fn{0x2816d}, o));
        speed = &m->ownSpeed;
    }
    speed->x -= change->x;
    speed->y -= change->y;
    speed->z -= change->z;
}

// The shape of a wall collider is the variable that tells in which piece of the canyon its object is.
WallHit* touchesTrack(Collider* c) {
    const Track* track = *static_cast<Ptr<Track>*>(c->shape.get());
    if (!track) return nullptr;
    const u32 walls = at<u32>(track->shape->unknown0[12]);
    if (!walls) return nullptr;
    const Vec& world = c->object->world;
    const Vec place = {world.x - track->pos.x, world.y - track->pos.y, world.z - track->pos.z};
    return touchesWalls(&place, &at<WallPlane>(walls), c);
}

WallHit* touchesWalls(const Vec* place, const WallPlane* p, Collider* c) {
    const Ptr<Motion> motion = c->object->motion;
    // Up to 0 when the collider's sphere reaches behind the plane.
    auto distance = [&](const WallPlane& w) {
        return dot(*place, Vec(w.normal)) + w.d - c->radius * 0x8000;
    };
    auto speedAlong = [&](const WallPlane& w) { return dot(Vec(w.normal), motion->speed) >> 15; };
    auto found = [&](const WallPlane& w, i32 distance) {
        // Only for an object that bounces: for others an old hit stays in there.
        if (c->flags & ForOwner) wallHit = {w.normal, -distance >> 15, speedAlong(w)};
        return &wallHit;
    };

    while (p->kind) {
        if (p->kind > 7) return nullptr;
        if (p->kind <= 4) {
            for (int n = p->kind; n > 0; n--, p++)
                if (i32 d = distance(*p); d < 1) return found(*p, d);
            continue;
        }

        const int count = p->kind - 3;
        i32 d[4];
        bool behind = true;
        for (int i = 0; i < count && behind; i++) {
            d[i] = distance(p[i]);
            behind = d[i] < 1;
        }
        if (!behind) {
            p += count;
            continue;
        }
        // The plane it came through: of two the nearest, of more the one it moves towards the fastest.
        if (count == 2) {
            const int hit = d[1] < d[0] ? 0 : 1;
            return found(p[hit], d[hit]);
        }
        int hit = 0;
        for (int i = 1; i < count; i++) {
            const i32 v = speedAlong(p[i]), best = speedAlong(p[hit]);
            if (v < best || (v == best && count == 3)) hit = i;
        }
        // With four planes the depth is always that of the third.
        return found(p[hit], d[count == 4 ? 2 : hit]);
    }
    return nullptr;
}

}  // namespace fly

// Shots, explosions and sparks, the end of an object that blows up, and the list of what a stage has to load.
#include "hits.h"

namespace fly {

namespace {
FLY_VAR(Ptr<Node>, objects, 0xd7050);
FLY_VAR(Ptr<Node>, behaviours, 0x754b0);
FLY_VAR(Ptr<Object>, aimedAt, 0x75388);
FLY_VAR(Ptr<Matrix>, shooterMatrix, 0xd2b44);
FLY_VAR(Ptr<Track>, trackOfShots, 0x76ab4);  // never set by the game: its shots fly through the walls
FLY_VAR(u8, nextIsSilent, 0x76b54);          // the next explosion makes no sound
FLY_VAR(u32, sparkRandom, 0x76b50);          // place in the table of random numbers
FLY_VAR(Motion, sparkMotion, 0x76b55);       // shared by all sparks
FLY_VAR(SpriteDef, explosionSprite, 0xb1f0c);
FLY_VAR(ModelDef, sparkModel, 0xb20f8);

constexpr Fn DrawSprite{0x2c4e9}, DrawModel{0x2d39e};
constexpr Fn StepShot{0x3d843}, StepExplosion{0x3df02}, StepWreck{0x3e601};

// Names of objects, eight bytes at most, are in the program.
constexpr u32 ShotName = 0x717a4, ExplosionName = 0x717ac, AttachedExplosionName = 0x717b2, SparkName = 0x717b9,
              WreckName = 0x717bf;
void setName(char* name, u32 from) { strcpy(name, &at<char>(from)); }

Behaviour* newBehaviour(Fn step, u32 size, u32 name) {
    Ptr<Behaviour> b = call<Behaviour*>(Fn{0x2677f}, step, size, 0);
    setName(b->name, name);
    return b;
}

void join(Behaviour* b, Ptr<Object> o) {
    b->object = o;
    o->behaviour = b;
}

void show(Behaviour* b) {
    link(&objects, &b->object->node);
    link(&behaviours, &b->node);
}

Shot* newShot(Behaviour* shooter, const Projectile* p, const Vec* at, const Vec* speed, bool isModel) {
    Shot* shot = static_cast<Shot*>(newBehaviour(StepShot, sizeof(Shot), ShotName));
    shot->shooter = shooter->object;

    Ptr<Object> o = call<Object*>(Fn{0x2a809});
    setName(o->name, ShotName);
    join(shot, o);
    if (isModel) {
        o->flags = 0x109002;
        o->anim.model = p->model;
        call(Fn{0x2a2ab}, &o->anim);
        o->draw = DrawModel;
    } else {
        o->flags = 0x9000;
        o->anim.def = p->sprite;
        call(Fn{0x2474a}, &o->anim);
        o->draw = DrawSprite;
    }
    call(Fn{0x2a996}, o.get());
    o->pos = *at;
    giveMotion(o, 0x5a);
    o->motion->speed = *speed;
    o->colliders = addCollider(o, 0x1f50, Sphere, o->flags >> 12 & 3, nullptr);
    o->colliders->damage = stage == 0 ? 0x199 : 0xf5;
    shot->time = now + p->life;
    show(shot);
    return shot;
}

Behaviour* newExplosion(const Vec* at, i32 radius, u32 name, u32 motionFlags) {
    if (!nextIsSilent) call(Fn{0x25205}, 0);
    nextIsSilent = 0;
    Behaviour* b = newBehaviour(StepExplosion, sizeof(Behaviour), name);
    Ptr<Object> o = call<Object*>(Fn{0x2a809});
    setName(o->name, ExplosionName);
    join(b, o);
    o->flags = 0x2e000;
    o->draw = DrawSprite;
    o->anim.def = &explosionSprite;
    call(Fn{0x2474a}, &o->anim);
    call(Fn{0x2a8c1}, o.get(), radius);
    o->pos = *at;
    giveMotion(o, motionFlags);
    o->flags2 = 0x24;
    show(b);
    return b;
}

i32 randomAngle(i32 range) { return call<i32>(Fn{0x24f58}, &sparkRandom, range); }
}  // namespace

Behaviour* fire(Behaviour* shooter, Weapon* weapon) {
    Object* from = shooter->object;
    Object* target = aimedAt;
    Local<Vec> at, angle, speed;
    shooterMatrix = call<Matrix*>(Fn{0x2816d}, from);
    call(Fn{0x29669}, &weapon->muzzle, at.get(), shooterMatrix.get());
    at->x += from->world.x;
    at->y += from->world.y;
    at->z += from->world.z;

    const u8 flags = weapon->flagBytes[0];
    if (!(flags & Weapon::NoSpeed) || flags & Weapon::Straight) {
        if (flags & Weapon::AtShip) {
            // The two angles are the wrong way round, x is up and down everywhere else: such a shot goes astray.
            const Vec d = {target->world.x - at->x, target->world.y - at->y, target->world.z - at->z};
            const i32 level = call<i32>(Fn{0x23f22}, d.z * d.z + d.x * d.x);
            angle->y = -call<i32>(Fn{0x28038}, d.y, level);
            angle->x = call<i32>(Fn{0x28038}, d.x, d.z);
        } else {
            angle->x = from->worldAngle.x + weapon->angle.x;
            angle->y = from->worldAngle.y + weapon->angle.y;
        }
        angle->z = from->worldAngle.z + weapon->angle.z;
        if (weapon->spread) {
            // Meant to be centred, but 0x80 is taken from the product: the spread is to one side.
            auto spread = [&] { return u32((random() & 0xff) * weapon->spread - 0x80) >> 7; };
            angle->x += spread();
            angle->y += spread();
        }
    }

    if (!(flags & Weapon::NoSpeed)) {
        if (flags & Weapon::Straight)
            *speed = {0, 0, weapon->speed};
        else {
            const i32 sinX = call<i32>(Fn{0x27ee4}, angle->x), sinY = call<i32>(Fn{0x27ee4}, angle->y);
            const i32 cosX = call<i32>(Fn{0x27eb7}, angle->x), cosY = call<i32>(Fn{0x27eb7}, angle->y);
            speed->x = (cosX * sinY >> 19) * weapon->speed >> 11;
            speed->y = (-sinX >> 4) * weapon->speed >> 11;
            speed->z = (cosX * cosY >> 19) * weapon->speed >> 11;
        }
    }
    return call<Behaviour*>(weapon->make, shooter, weapon->projectile.get(), at.get(), angle.get(), speed.get());
}

Behaviour* makeSpriteShot(Behaviour* shooter, Projectile* p, Vec* at, Vec*, Vec* speed) {
    call(Fn{0x25205}, 3);
    return newShot(shooter, p, at, speed, false);
}

Behaviour* makeModelShot(Behaviour* shooter, Projectile* p, Vec* at, Vec* angle, Vec* speed) {
    Shot* shot = newShot(shooter, p, at, speed, true);
    Object* o = shot->object;
    o->angle = *angle;
    if (stage == 1 && trackOfShots) {
        shot->track = trackOfShots;
        Ptr<Collider> c = addCollider(nullptr, TakesDamage, Sphere, 3, &shot->track);
        c->health = 0x1fa4;
        c->radius = o->anim.model->hitRadius;
        c->object = o;
        shot->walls = c;
    }
    return shot;
}

void stepShot(Shot* shot) {
    Object* o = shot->object;
    if (shot->walls) {
        call(Fn{0x40b22}, &shot->track, &o->world);
        if (!shot->track || shot->walls->flags & HitWall) {
            dropCollider(&shot->walls);
            nextIsSilent = 1;
            explode(shot);
            call(Fn{0x268a1}, shot);
            return;
        }
    }
    if (o->colliders->flags & 0xf * TouchedList || now - shot->time >= 0) {
        if (shot->walls) dropCollider(&shot->walls);
        call(Fn{0x268a1}, shot);
    }
}

// An explosion where the object is and as large. It comes towards the viewer.
Behaviour* explodeDrifting(Behaviour* b) {
    return driftingExplosionAt(&b->object->world, b->object->anim.def->radius);
}

Behaviour* driftingExplosionAt(const Vec* at, i32 radius) {
    Behaviour* b = newExplosion(at, radius, ExplosionName, 0x45a);
    b->object->motion->speed.z = -0x1900;
    return b;
}

// The same, but it stays where it is.
Behaviour* explode(Behaviour* b) { return explosionAt(&b->object->world, b->object->anim.def->radius); }

Behaviour* explosionAt(const Vec* at, i32 radius) { return newExplosion(at, radius, AttachedExplosionName, 0x408); }

void stepExplosion(Behaviour* b) {
    Object* o = b->object;
    const bool played = o->motion->flags & 0x1000 && o->flags & 0x20000;
    if (o->world.z < camera.z || played) call(Fn{0x268a1}, b);
}

// A spark on the skin of an object, at the side where it was hit.
Behaviour* sparkFromHit(Behaviour* b) {
    Object* o = b->object;
    if (!o) return nullptr;
    Vec at = o->world;
    if (Collider* c = o->colliders) {
        Local<Vec> direction;
        *direction = resultOf(c).push;
        if (c->flags & TakesPush) call(Fn{0x28dc4}, &resultOf(c).push, direction.get());
        const i32 radius = o->anim.def->radius;
        at.x += direction->x * radius * 7 / 8 >> 15;
        at.y += direction->y * radius * 7 / 8 >> 15;
        at.z += direction->z * radius * 7 / 8 >> 15;
    }
    Vec angle = {};
    if (o->motion) {  // backwards, within 30 degrees
        angle.x = randomAngle(0x2aaa) + o->worldAngle.x + 0x8000 - 0x1555;
        angle.y = randomAngle(0x2aaa) + o->worldAngle.y - 0x1555;
    } else {
        angle.x = randomAngle(0x10000);
        angle.y = randomAngle(0x10000);
    }
    return sparkAt(&at, &angle);
}

// The same, and the spark moves with the object.
Behaviour* attachedSparkFromHit(Behaviour* b) {
    Behaviour* s = sparkFromHit(b);
    if (!s) return nullptr;
    Object *spark = s->object, *o = b->object;
    unlink(&spark->node);
    spark->parent = nullptr;
    spark->pos.x -= o->world.x;
    spark->pos.y -= o->world.y;
    spark->pos.z -= o->world.z;
    spark->angle.x -= spark->worldAngle.x;
    spark->angle.y -= spark->worldAngle.y;
    spark->angle.z -= spark->worldAngle.z;
    link(&o->children, &spark->node);
    spark->parent = o;
    return s;
}

Behaviour* sparkAt(const Vec* at, const Vec* angle) {
    Ptr<Object> o = call<Object*>(Fn{0x2a809});
    setName(o->name, SparkName);
    o->flags = 0x10e002;
    o->draw = DrawModel;
    o->anim.model = &sparkModel;
    call(Fn{0x2a2ab}, &o->anim);
    call(Fn{0x2a996}, o.get());
    o->pos = *at;
    o->angle = *angle;
    o->motion = &sparkMotion;
    Behaviour* b = call<Behaviour*>(Fn{0x26969}, o.get(), 0x2000);
    o->flags2 = 0x24;
    show(b);
    return b;
}

// Puts a wreck in place of what drove the object: it slows down and goes through a script of explosions.
Behaviour* blowUp(Behaviour* b, Blast* script) {
    Ptr<Object> o = b->object;
    auto dropChildren = [&] {
        while (b->children) call(Fn{0x267d5}, b->children.get());
    };
    Wreck* w;
    if (b->size < sizeof(Wreck)) {
        w = static_cast<Wreck*>(newBehaviour(StepWreck, sizeof(Wreck), WreckName));
        w->flags = b->flags;
        w->object = o;
        o->behaviour = w;
        w->children = b->children;  // the wreck keeps the pointer to the first child, which goes right after
        b->object = nullptr;
        dropChildren();
        link(&b->node.next, &w->node);
        call(Fn{0x268a1}, b);
    } else {
        w = static_cast<Wreck*>(b);
        w->step = StepWreck;
        setName(w->name, WreckName);
        dropChildren();
        if (o) dropCollider(&o->colliders);
    }
    w->body = w->object;
    w->next = script;

    if (o && o->motion && !(o->motion->flags & 1)) {
        Motion* m = o->motion;
        if (m->flags & 0x40) {
            m->accel = {};
            if (m->flags & 0x20) call(Fn{0x29669}, &m->ownSpeed, &m->speed, call<Matrix*>(Fn{0x2816d}, o));
        }
        m->flags |= 0x80;
        m->flags &= ~0x220;
    }
    b->time = now;  // not the wreck's, when that is a new one: it goes through the script at once
    return w;
}

void stepWreck(Wreck* w) {
    if (w->object && w->object->motion) {
        Motion* m = w->object->motion;
        m->accel = {-(m->speed.x * 2) >> 1, -(m->speed.y * 2) >> 1, -(m->speed.z * 2) >> 1};
    }
    Object* body = w->body;
    for (Blast* next = w->next; now - w->time >= next->time; w->next = ++next) {
        if (next->time < 0) {
            if (w->unknown18 == 0) call(Fn{0x268a1}, w);
            break;
        }
        auto scaled = [&](i32 v) { return w->body->size * v / 0x2000; };
        Local<Vec> at;
        *at = next->at;
        if (next->options & Blast::ScaledPlace) *at = {scaled(at->x), scaled(at->y), scaled(at->z)};
        const i32 size = next->options & Blast::ScaledSize ? scaled(next->size) : next->size;

        auto count = [&](Behaviour* b) {
            w->unknown18++;
            b->object->liveCount = reinterpret_cast<i32*>(&w->unknown18);
            return b->object.get();
        };
        switch (next->kind) {
            case Blast::Attached: {
                Object* o = count(explosionAt(at.get(), size));
                unlink(&o->node);
                o->parent = nullptr;
                link(&body->children, &o->node);
                o->parent = body;
                call(Fn{0x265e1}, o);
                break;
            }
            case Blast::Drifting:
                call(Fn{0x29669}, at.get(), at.get(), call<Matrix*>(Fn{0x2816d}, body));
                at->x += body->world.x;
                at->y += body->world.y;
                at->z += body->world.z;
                count(driftingExplosionAt(at.get(), size));
                break;
            case Blast::Spark:  // at a place in the world: the body's is not added
                count(sparkAt(at.get(), &next->angle));
                break;
            case Blast::Hide:
                body->flags |= 4;
                break;
        }
    }
    call(Fn{0x2681c}, w->children.get());
}

// ---- What a stage loads ----

bool loadAsset(Asset* a) {
    switch (a->kind) {
        case Asset::Sprite:
            return call<bool>(Fn{0x243c3}, a->def);
        case Asset::Texture:
            return call<bool>(Fn{0x29e69}, a->def);
        case Asset::Model:
            return call<bool>(Fn{0x2a0bf}, a->def);
    }
    return false;
}

void unloadAsset(Asset* a) {
    switch (a->kind) {
        case Asset::Sprite:
            call(Fn{0x2466c}, a->def);
            break;
        case Asset::Texture:
            call(Fn{0x2a004}, a->def);
            break;
        case Asset::Model:
            call(Fn{0x2a257}, a->def);
            break;
    }
}

namespace {
// The byte that says that it is loaded, and the bit in it.
struct Mark {
    u8* byte;
    u8 bit;
};
Mark markOf(const Asset* a) {
    switch (a->kind) {
        case Asset::Sprite:
            return {&at<u8>(a->def + 0x25), 0x80};
        case Asset::Texture:
            return {&at<u8>(a->def + 9), 0x80};
        case Asset::Model:
            return {&at<u8>(a->def + 0x4c), 1};
    }
    return {nullptr, 0};
}
}  // namespace

void markLoaded(Asset* a) {
    if (Mark m = markOf(a); m.byte) *m.byte |= m.bit;
}

bool isLoaded(Asset* a) {
    const Mark m = markOf(a);
    return !m.byte || *m.byte & m.bit;
}

// The first entry of a list is skipped in both.
bool allLoaded(Asset* list) {
    Asset* a = list + 1;
    while (a->kind && isLoaded(a)) a++;
    return !a->kind;
}

bool noneLoaded(Asset* list) {
    Asset* a = list + 1;
    while (!isLoaded(a)) a++;
    return !a->kind;
}

}  // namespace fly

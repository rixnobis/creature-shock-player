// Shots, explosions and sparks, the end of an object that blows up, and the list of what a stage has to load.
#include "hits.h"

namespace fly {

namespace {
FLY_VAR(Ptr<Object>, aimedAt, 0x75388);
FLY_VAR(Ptr<Matrix>, shooterMatrix, 0xd2b44);
FLY_VAR(Ptr<Track>, trackOfShots, 0x76ab4);  // set while a gun of the canyon fires; the player's shots fly through the walls
FLY_VAR(u8, nextIsSilent, 0x76b54);          // the next explosion makes no sound
FLY_VAR(u32, sparkRandom, 0x76b50);          // place in the table of random numbers
FLY_VAR(Motion, sparkMotion, 0x76b55);       // shared by all sparks

constexpr Fn DrawSprite = address::drawAsSprite, DrawModel = address::drawAsModel;
constexpr Fn StepShot = address::stepShot, StepExplosion = address::stepExplosion, StepWreck = address::stepWreck;

// Names of objects, eight bytes at most, are in the program.
constexpr u32 ShotName = 0x717a4, ExplosionName = 0x717ac, AttachedExplosionName = 0x717b2, SparkName = 0x717b9,
              WreckName = 0x717bf;
void setName(char* name, u32 from) { strcpy(name, &at<char>(from)); }

Behaviour* namedBehaviour(Fn step, u32 size, u32 name) {
    Ptr<Behaviour> b = newBehaviour(step, size, 0);
    setName(b->name, name);
    return b;
}

void join(Behaviour* b, Ptr<Object> o) {
    b->object = o;
    o->behaviour = b;
}

void addToWorld(Behaviour* b) {
    link(&objects, &b->object->node);
    link(&behaviours, &b->node);
}

Shot* newShot(Behaviour* shooter, const Projectile* p, const Vec* at, const Vec* speed, bool isModel) {
    Shot* shot = static_cast<Shot*>(namedBehaviour(StepShot, sizeof(Shot), ShotName));
    shot->shooter = shooter->object;

    Ptr<Object> o = newObject();
    setName(o->name, ShotName);
    join(shot, o);
    if (isModel) {
        o->flags = 0x109002;
        o->anim.model = p->model;
        startModelAnimation(&o->anim);
        o->draw = DrawModel;
    } else {
        o->flags = 0x9000;
        o->anim.def = p->sprite;
        startAnimation(&o->anim);
        o->draw = DrawSprite;
    }
    setNaturalSize(o.get());
    o->pos = *at;
    giveMotion(o, 0x5a);
    o->motion->speed = *speed;
    o->colliders = addCollider(o, 0x1f50, Sphere, o->flags >> 12 & 3, nullptr);
    o->colliders->damage = stage == 0 ? 0x199 : 0xf5;
    shot->time = now + p->life;
    addToWorld(shot);
    return shot;
}

Behaviour* newExplosion(const Vec* at, i32 radius, u32 name, u32 motionFlags) {
    if (!nextIsSilent) playEffect(0);
    nextIsSilent = 0;
    Behaviour* b = namedBehaviour(StepExplosion, sizeof(Behaviour), name);
    Ptr<Object> o = newObject();
    setName(o->name, ExplosionName);
    join(b, o);
    o->flags = 0x2e000;
    o->draw = DrawSprite;
    o->anim.def = &explosionSprite;
    startAnimation(&o->anim);
    setSize(o.get(), radius);
    o->pos = *at;
    giveMotion(o, motionFlags);
    o->flags2 = 0x24;
    addToWorld(b);
    return b;
}

i32 randomAngle(i32 range) { return noise(&sparkRandom, range); }
}  // namespace

Behaviour* fire(Behaviour* shooter, Weapon* weapon) {
    Object* from = shooter->object;
    Object* target = aimedAt;
    Local<Vec> at, angle, speed;
    shooterMatrix = worldMatrix(from);
    turn(&weapon->muzzle, at.get(), shooterMatrix.get());
    at->x += from->world.x;
    at->y += from->world.y;
    at->z += from->world.z;

    const u8 flags = weapon->flagBytes[0];
    if (!(flags & Weapon::NoSpeed) || flags & Weapon::Straight) {
        if (flags & Weapon::AtShip) {
            // The two angles are the wrong way round, x is up and down everywhere else: such a shot goes astray.
            const Vec d = {target->world.x - at->x, target->world.y - at->y, target->world.z - at->z};
            const i32 level = squareRoot(d.z * d.z + d.x * d.x);
            angle->y = -arcTangent(d.y, level);
            angle->x = arcTangent(d.x, d.z);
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
            const i32 sinX = sine(angle->x), sinY = sine(angle->y);
            const i32 cosX = cosine(angle->x), cosY = cosine(angle->y);
            speed->x = (cosX * sinY >> 19) * weapon->speed >> 11;
            speed->y = (-sinX >> 4) * weapon->speed >> 11;
            speed->z = (cosX * cosY >> 19) * weapon->speed >> 11;
        }
    }
    return call<Behaviour*>(weapon->make, shooter, weapon->projectile.get(), at.get(), angle.get(), speed.get());
}

Behaviour* makeSpriteShot(Behaviour* shooter, Projectile* p, Vec* at, Vec*, Vec* speed) {
    playEffect(3);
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
        followPiece(&shot->track, &o->world);
        if (!shot->track || shot->walls->flags & HitWall) {
            dropCollider(&shot->walls);
            nextIsSilent = 1;
            explode(shot);
            startDying(shot);
            return;
        }
    }
    if (o->colliders->flags & 0xf * TouchedList || now - shot->time >= 0) {
        if (shot->walls) dropCollider(&shot->walls);
        startDying(shot);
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
    if (o->world.z < camera.z || played) startDying(b);
}

// A spark on the skin of an object, at the side where it was hit.
Behaviour* sparkFromHit(Behaviour* b) {
    Object* o = b->object;
    if (!o) return nullptr;
    Vec at = o->world;
    if (Collider* c = o->colliders) {
        Local<Vec> direction;
        *direction = resultOf(c).push;
        if (c->flags & TakesPush) normalize(&resultOf(c).push, direction.get());
        const i32 radius = o->anim.def->radius;
        at.x += direction->x * radius * 7 / 8 >> 15;
        at.y += direction->y * radius * 7 / 8 >> 15;
        at.z += direction->z * radius * 7 / 8 >> 15;
    }
    // The original forgets to set the roll. What it finds there is the size of the screen in bytes, which the main
    // loop has left on the stack.
    Vec angle = {0, 0, 320 * 200};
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
    Ptr<Object> o = newObject();
    setName(o->name, SparkName);
    o->flags = 0x10e002;
    o->draw = DrawModel;
    o->anim.model = &sparkModel;
    startModelAnimation(&o->anim);
    setNaturalSize(o.get());
    o->pos = *at;
    o->angle = *angle;
    o->motion = &sparkMotion;
    Behaviour* b = removeAfter(o.get(), 0x2000);
    o->flags2 = 0x24;
    addToWorld(b);
    return b;
}

// Puts a wreck in place of what drove the object: it slows down and goes through a script of explosions.
Behaviour* blowUp(Behaviour* b, Blast* script) {
    Ptr<Object> o = b->object;
    auto dropChildren = [&] {
        while (b->children) removeBehaviour(b->children.get());
    };
    Wreck* w;
    if (b->size < sizeof(Wreck)) {
        w = static_cast<Wreck*>(namedBehaviour(StepWreck, sizeof(Wreck), WreckName));
        w->flags = b->flags;
        w->object = o;
        o->behaviour = w;
        w->children = b->children;  // the wreck keeps the pointer to the first child, which goes right after
        b->object = nullptr;
        dropChildren();
        link(&b->node.next, &w->node);
        startDying(b);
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
            if (m->flags & 0x20) turn(&m->ownSpeed, &m->speed, worldMatrix(o));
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
            if (w->unknown18 == 0) startDying(w);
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
                placeInWorld(o);
                break;
            }
            case Blast::Drifting:
                turn(at.get(), at.get(), worldMatrix(body));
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
    runBehaviours(w->children.get());
}

// ---- What a stage loads ----

bool loadAsset(const Asset* a) {
    switch (a->kind) {
        case Asset::Sprite:
            return loadSprite(a->as<SpriteDef>());
        case Asset::Texture:
            return loadModelTextures(a->as<ModelDef>());
        case Asset::Model:
            return loadCanyonTextures(a->as<CanyonTextures>());
    }
    return false;
}

void unloadAsset(const Asset* a) {
    switch (a->kind) {
        case Asset::Sprite:
            unloadSprite(a->as<SpriteDef>());
            break;
        case Asset::Texture:
            dropModelTextures(a->as<ModelDef>());
            break;
        case Asset::Model:
            dropCanyonTextures(a->as<CanyonTextures>());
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
            return {&at<u8>(a->what.a + 0x25), 0x80};
        case Asset::Texture:
            return {&at<u8>(a->what.a + 9), 0x80};
        case Asset::Model:
            return {&at<u8>(a->what.a + 0x4c), 1};
    }
    return {nullptr, 0};
}
}  // namespace

void markLoaded(const Asset* a) {
    if (Mark m = markOf(a); m.byte) *m.byte |= m.bit;
}

bool isLoaded(const Asset* a) {
    const Mark m = markOf(a);
    return !m.byte || *m.byte & m.bit;
}

// The first entry of a list is skipped in both.
bool allLoaded(const Asset* list) {
    const Asset* a = list + 1;
    while (a->kind && isLoaded(a)) a++;
    return !a->kind;
}

bool noneLoaded(const Asset* list) {
    const Asset* a = list + 1;
    while (!isLoaded(a)) a++;
    return !a->kind;
}

}  // namespace fly

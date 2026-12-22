// The second mission's enemies that travel: the train, the cargo ships and the drones.
#include "foes2.h"

namespace fly {

using namespace foetools;

namespace {

FLY_VAR(ConvoyDef, trainDef, 0xe1f4c);
FLY_VAR(ConvoyDef, cargoDef, 0xe1f8c);

// Track::flags, bits 0 and 1
enum TrackKind { Fork = 1, Join = 3 };
u32 kindOf(const Track* t) { return t->flags & 3; }

// Without a waypoint this reads the place from address 0, as the original does.
void setCourse(Course* c, const Waypoint* way) { setTarget(&c->goal, &at<Waypoint>(addressOf(way)).pos); }

Waypoint* appendWaypoint(Ptr<Waypoint>* way, Waypoint* last, const Vec& pos) {
    Local<Vec> p;
    *p = pos;
    Waypoint* w = newWaypoint(1, p.get());
    link(*way ? &last->node.next : reinterpret_cast<Ptr<Node>*>(way), &w->node);
    return w;
}

}  // namespace

// ---- Convoys ----

Behaviour* makeTrain(Track* track) {
    struct Start {
        Vec pos;
        ShortAngle angle;
    };
    const Start& start = at<Start>(0x764fc);
    Vec pos = track->pos + start.pos;
    ConvoyDef& d = trainDef;
    d.kind = 0;
    d.flags = 0;
    d.followers = 4;
    d.isSprite = 1;
    d.fastest = 0x1e00;
    d.slowest = 0xa00;
    d.slowerPerCar = 0x500;
    d.first = {ConvoyCar::Engine, 0x999, 0x266, 0xe00, Ptr<void>::at(0x85734)};
    d.other = {ConvoyCar::Carriage, 0x666, 0x266, 0xc80, Ptr<void>::at(0x857fc)};
    return makeConvoy(&pos, &start.angle, &d, track);
}

Behaviour* makeCargoShips(Track* track, const Spawn* place) {
    Vec pos = track->pos + Vec{place->x, place->y, place->z};
    ConvoyDef& d = cargoDef;
    d.kind = 1;
    d.flags = 4;
    d.followers = 3;
    d.isSprite = 1;
    d.fastest = 0x2600;
    d.slowest = 0x1e00;
    d.slowerPerCar = 0x200;
    d.first = {ConvoyCar::FirstShip, 0x999, 0x199, 0x780, Ptr<void>::at(0x85494)};
    d.other = {ConvoyCar::OtherShip, 0xccc, 0x199, 0x780, Ptr<void>::at(0x85494)};
    return makeConvoy(&pos, &place->angle, &d, track);
}

ConvoyCar* makeConvoyCar(const Vec* pos, const ShortAngle* angle, ConvoyDef* def, ConvoyCar* ahead) {
    const ConvoyDef::Car& type = ahead ? def->other : def->first;
    Ptr<Object> o = makeFixture(def->isSprite, pos, angle, type.def);
    if (!o) return nullptr;
    ConvoyCar* car = static_cast<ConvoyCar*>(newBehaviour(address::stepConvoyCar, u32(sizeof(ConvoyCar)), 0));
    if (!car) {
        giveObjectBack(o);
        return nullptr;
    }
    o->flags |= 0x5000;
    if (def->kind == 0) o->flags |= 0x40000000;
    if (!(def->flags & 1) || !ahead) {
        Ptr<Motion> m = giveMotion(o, 0x1ea);
        m->ownSpeed.z = def->speed;
    }
    if (!(def->flags & 2) || !ahead) {
        giveCollider(o, 0x1611, type.health, type.damage);
        if (def->flags & 4) {
            // Means the track of the car ahead but reads another field. makeConvoy sets the right one.
            car->track = at<Ptr<Track>>(addressOf(ahead) + 0x68);
            Ptr<Collider> c = addCollider(static_cast<Object*>(nullptr), 1, 0, 3, &car->track);
            c->object = o;
            car->wallCollider = c;
        }
    }
    car->role = ConvoyCar::Role(type.role);
    addToScene(o);
    setName(car->name, 0x71757);
    connect(car, o);
    if (ahead)
        link(&ahead->node.next, &car->node);
    else
        addBehaviour(car);
    return car;
}

// Takes a car out of its convoy, which breaks in two, and forgets its way.
void uncouple(ConvoyCar* car) {
    i32 lost = car->carsBehind + 1;
    for (ConvoyCar* c = car->ahead(); c; c = c->ahead()) c->carsBehind -= lost;
    if (car->link.ahead) car->link.ahead->behind = nullptr;
    if (car->link.behind) car->link.behind->ahead = nullptr;
    car->link.behind = car->link.ahead = nullptr;
    while (car->way) dropWaypoint(car->way);
}

ConvoyCar* makeConvoy(const Vec* pos, const ShortAngle* angle, ConvoyDef* def, Track* track) {
    def->speed = def->fastest - i32(def->followers) * def->slowerPerCar;
    if (def->speed < def->slowest) def->speed = def->slowest;
    def->track = track;
    ConvoyCar* first = makeConvoyCar(pos, angle, def, nullptr);
    if (!first) return nullptr;
    first->fastest = def->fastest;
    first->slowest = def->slowest;
    first->slowerPerCar = def->slowerPerCar;
    first->thrust = 0x780;
    first->length = def->first.length;
    first->track = track;
    Local<Vec> direction;
    *direction = {0, 0, 0x7fff};
    turnBy(direction.get(), direction.get(), matrixOf(first->object));
    first->direction = *direction;

    Vec next = *pos + scaled(*direction, -def->first.length);
    Vec step = scaled(*direction, -def->other.length);
    ConvoyCar* last = first;
    for (u32 n = def->followers; n > 0 && last; n--) {
        ConvoyCar* ahead = last;
        ahead->carsBehind = n;
        ahead->length = def->other.length;
        last = makeConvoyCar(&next, angle, def, ahead);
        next = next + step;
        if (!last) break;
        ahead->link.behind = &last->link;
        last->link.ahead = &ahead->link;
        last->direction = *direction;
        last->thrust = -0x280;
        last->track = track;
    }

    if (def->kind == 1) {
        Local<Ptr<Track>> from;
        *from = track;
        layCargoWaypoints(from.get(), pos, &first->way);
        first->course.object = first->object;
        first->course.tuning = Ptr<i32>::at(0x7650e);
        setCourse(&first->course, first->way);
    }
    return first;
}

static void setCarSpeed(ConvoyCar* car, Motion* m) {
    i32 top = car->fastest - car->carsBehind * car->slowerPerCar;
    if (top < car->slowest) top = car->slowest;
    if (m->ownSpeed.z >= top) return;
    m->ownSpeed.z += (car->thrust * frameTime) >> 14;
    if (m->ownSpeed.z > top) m->ownSpeed.z = top;
}

static void burstCar(ConvoyCar* car) {
    uncouple(car);
    burstInCanyon(car);
    finish(car);
}

// The car hangs behind the one ahead and turns after it.
static void follow(ConvoyCar* car, const ConvoyCar* ahead, Object* o, Motion* m) {
    Ptr<Object> front = ahead->object;
    Local<Matrix> turn;
    makeRotation(front->worldAngle.z, front->worldAngle.x, front->worldAngle.y, turn.get());
    Local<Vec> direction;
    *direction = {0, 0, 0x7fff};
    turnBy(direction.get(), direction.get(), turn.get());
    o->pos = front->world + scaled(*direction, -ahead->length);
    m->ownSpeed.z = 0;
    car->speed = ahead->speed;
    Vec change = front->worldAngle - o->worldAngle;
    o->angle.z += change.z >> 3;
    o->angle.x += change.x >> 3;
    o->angle.y += change.y >> 3;
}

void stepConvoyCar(ConvoyCar* car) {
    enum { Flying, Sinking };
    Ptr<Object> o = car->object;
    Ptr<Motion> m = o->motion;
    Ptr<Collider> c = o->colliders;
    bool dead = isBehind(o);
    if (dead) {
        if (car->wallCollider) freeCollider(&car->wallCollider);
        uncouple(car);
        finish(car);
    }
    if (c && isDestroyed(c)) {
        if (car->wallCollider) freeCollider(&car->wallCollider);
        burstCar(car);
        dead = true;
    }
    if (dead) return;

    bool hitWall = car->wallCollider && (car->wallCollider->flagBytes[2] & 0x80);
    switch (car->role) {
        case ConvoyCar::Engine: setCarSpeed(car, m); break;
        case ConvoyCar::Carriage:
            if (const ConvoyCar* ahead = car->ahead())
                m->ownSpeed.z = ahead->object->motion->ownSpeed.z;
            else {
                // Without its engine it rolls to a stop
                m->ownSpeed.z += (car->thrust * frameTime) >> 14;
                if (m->ownSpeed.z < 0) m->ownSpeed.z = car->thrust = 0;
            }
            break;
        case ConvoyCar::FirstShip:
            if (hitWall) {
                freeCollider(&car->wallCollider);
                burstCar(car);
                break;
            }
            setCarSpeed(car, m);
            car->speed = m->ownSpeed.z;
            followPiece(&car->track, &o->world);
            if (!car->way) {
                car->state = Sinking;
                m->accel.y = 0x300;
            }
            if (car->state == Sinking) {
                i32 floor = car->track->pos.y + car->track->shape->bottom;
                if (u32(o->world.y) + (u32(radiusOf(o) * 3) >> 2) >= u32(floor)) burstCar(car);
            } else
                car->way = followWaypoints(car->way, &car->course);
            break;
        case ConvoyCar::OtherShip: {
            const ConvoyCar* ahead = car->ahead();
            if (hitWall) {
                if (ahead)
                    car->wallCollider->flagBytes[2] &= 0xe;
                else {
                    freeCollider(&car->wallCollider);
                    burstCar(car);
                }
            }
            if (ahead)
                follow(car, ahead, o, m);
            else {
                car->state = Sinking;
                m->accel.y = 0x300;
                m->ownSpeed.z = car->speed;
            }
            break;
        }
    }
}

// ---- Drones: show the way through the canyon ----

static void startDrone(Drone* drone, Object* o, Behaviour* follower) {
    connect(drone, o);
    drone->follower = follower;
    o->colliders = takeCollider(o, 0x410);
    o->colliders->damage = 0x2000;
    drone->course.object = o;
    drone->course.tuning = Ptr<i32>::at(0x76536);
    drone->course.steer = address::steerDrone;
}

static void startRoute(Drone* drone, Track* track, RouteStep* route, u32 step, u32 length) {
    drone->routeStep = step;
    drone->routeLength = length;
    drone->route = route;
    drone->track = track;
    layWaypoints(&drone->track, drone->route, &drone->way);
    setCourse(&drone->course, drone->way);
    addBehaviour(drone);
}

FLY_VAR(RouteStep, mainRoute, 0x8ee48);
constexpr i32 MainRouteLength = 0x21;

Behaviour* makeDrone(Track* track, Behaviour* follower) {
    const ShortAngle straight = {0, 0, 0};
    Vec pos = track->pos + Vec{0, -0xf00, 0x1900};
    Ptr<Object> o = makeFixture(2, &pos, &straight, mem + 0x85978);
    addToScene(o);
    o->flags |= 0x5000;
    Drone* drone = newFoe<Drone>(address::stepDrone, 0x7176f);
    startDrone(drone, o, follower);
    Ptr<Motion> m = giveMotion(o, 0x1ea);
    m->ownSpeed.z = 0x2800;
    startRoute(drone, track, &mainRoute + 1, 1, MainRouteLength);
    return drone;
}

// Flies into the wrong branch of the next fork.
Behaviour* makeDecoyDrone(Track* track, const Spawn* place) {
    // The place is not used: it starts at the origin of the piece of canyon
    Ptr<Object> o = makeFixture(2, &track->pos, &place->angle, mem + 0x85af4);
    addToScene(o);
    o->flags |= 0x5000;
    Drone* drone = newFoe<Drone>(address::stepDrone, 0x71775);
    startDrone(drone, o, player);
    giveMotion(o, 0x1ea)->ownSpeed.z = 0;
    drone->ownsRoute = 1;

    auto* route = static_cast<RouteStep*>(allocateClear(3 * sizeof(RouteStep)));
    Ptr<Track> t = track;
    while (kindOf(t) != Fork) t = t->next[0];
    const RouteStep* right = &mainRoute;
    for (i32 n = MainRouteLength; t.a != right->to.a && n > 0; n--) right++;
    route[0].to = t;
    if (right->flags & 4) {
        route[0].flags = 9;
        t = t->next[1];
    } else {
        route[0].flags = 5;
        t = t->next[0];
    }
    while (kindOf(t) != Join) t = t->next[0];
    route[1] = {0, t};
    route[2] = {0x10, t};
    startRoute(drone, track, route, 0, 3);
    return drone;
}

void stepDrone(Drone* drone) {
    Ptr<Object> o = drone->object;
    Ptr<Motion> m = o->motion;
    Ptr<Behaviour> follower = drone->follower;
    auto burstDrone = [&] {
        explosionAt(&o->world, radiusOf(o) * 2);
        finish(drone);
    };

    // Stays 0x3c00 ahead of the ship, at half to one and a half of its speed
    i32 late = 0x3c00 - (o->world.z - follower->object->world.z);
    m->accel.z = limit((late << 7) / 0x80, -0xc80, 0xc80);
    i32 speed = at<i32>(follower.a + 0x70);
    m->ownSpeed.z = limit(m->ownSpeed.z, (speed << 12) / 0x2000, speed * 0x3000 / 0x2000);

    if (!drone->route) {
        m->ownSpeed.z = 0;
        return;
    }
    drone->way = followWaypoints(drone->way, &drone->course);
    if (drone->way) return;
    drone->routeStep++;
    if (drone->routeStep > drone->routeLength) {
        drone->route = nullptr;
        return;
    }
    drone->route = drone->route + 1;
    if (drone->route->flags & 0x10) {
        if (drone->ownsRoute) release(drone->route - drone->routeStep);
        burstDrone();
        return;
    }
    layWaypoints(&drone->track, drone->route, &drone->way);
    if (drone->way)
        setCourse(&drone->course, drone->way);
    else
        burstDrone();
}

// Moves on along a list of waypoints. The result is the one to fly to from now on.
Waypoint* followWaypoints(Waypoint* way, Course* course) {
    call(course->steer ? course->steer : address::steerTo, course->object, course, course->tuning);
    if (!(course->goal.flags & 2) || !way) return way;
    Waypoint* next = reinterpret_cast<Waypoint*>(way->node.next.get());
    unlink(&way->node);
    giveBack(&waypointPool, &way->node);
    if (next) setCourse(course, next);
    return next;
}

// Lays waypoints from *track, which moves on, to the end of the step.
Waypoint* layWaypoints(Ptr<Track>* track, const RouteStep* step, Ptr<Waypoint>* way) {
    struct Path {  // the points to pass in a shape of canyon
        Ptr<Vec> points;
        i32 count;
    };
    constexpr u32 Paths = 0x766f6, PathsRight = 0x7681e;  // by shape
    const Vec middle = {0, 0, 0};
    const bool left = step->flags & 4;

    Ptr<Track> t = *track;
    Ptr<Track> end = !(step->flags & 1) ? step->to : left ? step->to->next[0] : step->to->next[1];
    Waypoint* last = nullptr;
    while (t.a != end.a && kindOf(t) != Join) {
        t = kindOf(t) == Fork && !left ? t->next[1] : t->next[0];
        bool right = kindOf(t) == Fork && !left;
        const Path& path = (&at<Path>(right ? PathsRight : Paths))[t->flagBytes[2]];
        const Vec* points = path.points ? path.points.get() : &middle;
        i32 count = path.points ? path.count : 1;
        for (i32 i = 0; i < count; i++) last = appendWaypoint(way, last, t->pos + points[i]);
    }
    *track = t;
    return *way;
}

// A way at random through the next pieces of the canyon, up to a fork.
Waypoint* layCargoWaypoints(const Ptr<Track>* track, const Vec* from, Ptr<Waypoint>* way) {
    constexpr i32 MostPieces = 20, Aside = 0x1900;
    Ptr<Track> t = *track;
    Vec pos = *from;
    Waypoint* last = nullptr;
    *way = nullptr;
    for (i32 n = 0; kindOf(t) != Fork && n < MostPieces; n++) {
        t = t->next[0];
        if (!t) break;
        i32 x = t->pos.x + (t->flags & 0x40 ? randomBelow(0xc00) - 0x600 : randomBelow(0x2d00) - 0x1680);
        i32 aside = x - pos.x;
        pos.x = aside > Aside ? pos.x + Aside : aside < -Aside ? pos.x - Aside : x;
        pos.y = t->pos.y + randomBelow(0xa00) - 0x500;
        pos.z = t->pos.z;
        last = appendWaypoint(way, last, pos);
    }
    return *way;
}

// Turns the drone towards its waypoint, half of the way each frame.
u8 steerDrone(Object* o, Course* course, i32*) {
    Vec way = course->goal.at - o->world;
    i32 flat = way.x * way.x + way.z * way.z;
    i32 yaw = angleOf(way.x, way.z);
    i32 pitch = angleOf(-way.y, rootOf(flat));
    i32 distance = rootOf(way.y * way.y + flat);
    i32 shift = frameTime < 0 ? 2 : 3;
    o->angle.y += ((yaw - o->angle.y) << shift) >> 4;
    o->angle.x += ((pitch - o->angle.x) << shift) >> 4;
    o->angle.z += (o->angle.y / 2 - o->angle.z) >> 4;  // leans into the curve
    o->angle = {i16(o->angle.x), i16(o->angle.y), limit(i16(o->angle.z), -0x2000, 0x2000)};

    if (distance < 0x280 || way.z <= 0)
        course->goal.flags |= 2;
    else if (distance < course->goal.distance)
        course->goal.flags |= 1;
    else if (course->goal.flags & 1)  // it was nearer already
        course->goal.flags |= 2;
    course->goal.distance = distance;
    return course->goal.flags & 2;
}

}  // namespace fly

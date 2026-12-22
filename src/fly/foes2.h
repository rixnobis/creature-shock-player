// The records of the second mission's enemies.
#pragma once
#include "foes1b.h"

namespace fly {

// The records of this mission are packed. Their fields may lie anywhere, which every machine we run on allows.
#pragma GCC diagnostic ignored "-Waddress-of-packed-member"
#pragma pack(push, 1)

struct ShortAngle {
    i16 x, y, z;
};

// What stands in a piece of the canyon.
struct Placement {
    u16 kind;  // see FoeKind
    i16 x, y, z;
    ShortAngle angle;
};
static_assert(sizeof(Placement) == 14);

struct FoeKind {
    u8 flags;  // 1 model, 2 sprite
    u8 unknown1[3];
    Ptr<void> def;
    i32 unknown8;
    Fn make;
};
static_assert(sizeof(FoeKind) == 16);

struct Waypoint {
    Node node;
    u32 kind;
    Vec pos;
};

// What is needed to fly to a point: 0x26b86 sets the point, `steer` turns the object a bit towards it.
struct Course {
    u32 flags;  // 1 comes nearer, 2 reached
    Vec target;
    i32 distance;
    i32 unknown14[2];
    Ptr<Object> object;
    Ptr<i32> tuning;
    Fn steer;  // 0: 0x26bd7
};
static_assert(sizeof(Course) == 0x28);

struct Barrier : Behaviour {
    u32 opens;  // 1 to the left, 2 to the right
    i32 end;
};

struct Geyser : Behaviour {
    i32 unknown30, unknown34;
    i32 period;   // 0x38, frames from flame to flame
    i32 counter;
    i32 burst;    // 0x40, time it spits
    i32 pause;
};
static_assert(sizeof(Geyser) == 0x48);

struct LaserPod : Behaviour {
    Ptr<Track> track;
};

// The gun that jumps out of a laser pod, turns, and falls back.
struct PodGun : Behaviour {
    i32 closeAt, goneAt;  // 0x30, heights
    u32 shot;
    Ptr<Track> track;
};
static_assert(sizeof(PodGun) == 0x40);

struct ProximityMine : Behaviour {
    Vec home;
    Ptr<Collider> trigger;
};
static_assert(sizeof(ProximityMine) == 0x40);

struct TurboRing : Behaviour {
    Vec home;
};

struct ConvoyDef {
    struct Car {
        u8 role;  // see ConvoyCar::Role
        i32 health, damage;
        i32 length;
        Ptr<void> def;
    };
    u8 kind;    // 0 train, 1 cargo ships
    u32 flags;  // 1: only the first moves by itself, 2: only the first can be hit, 4: each reacts to walls
    u32 followers;
    u8 isSprite;
    Car first, other;
    i32 slowest, fastest;
    i32 slowerPerCar;
    i32 speed;
    Ptr<Track> track;
};
static_assert(sizeof(ConvoyDef) == 0x40);

struct CarLink {
    Ptr<CarLink> behind, ahead;
};
struct ConvoyCar : Behaviour {
    enum Role : u8 { Engine, Carriage, FirstShip, OtherShip };
    CarLink link;
    Role role;          // 0x38
    i32 carsBehind;     // 0x39
    i32 length;         // 0x3d
    Vec direction;      // 0x41
    i32 thrust;         // 0x4d
    i32 slowest, fastest, slowerPerCar;
    Ptr<Waypoint> way;  // 0x5d
    Course course;      // 0x61
    Ptr<Track> track;   // 0x89
    i32 speed;          // 0x8d
    Ptr<Collider> wallCollider;  // 0x91

    ConvoyCar* ahead() const {
        return link.ahead ? &at<ConvoyCar>(link.ahead.a - u32(sizeof(Behaviour))) : nullptr;
    }
};
static_assert(sizeof(ConvoyCar) == 0x95);

// One end of a pair that keeps a laser beam between them.
struct LaserPost : Behaviour {
    u32 side;  // 1 the one that keeps the beam, 2 the other
    Ptr<LaserPost> partner;
    Ptr<Object> beam;
    i32 period;
    i32 lastTime;  // 0x40
    i32 unknown44, unknown48;
    i32 phase;     // 0x4c, 0..31
    Ptr<struct BeamModel> model;
    Ptr<i16> corners;
};
static_assert(sizeof(LaserPost) == 0x58);
struct BeamModel {
    ModelDef def;
    foetools::Box box;
};
static_assert(sizeof(BeamModel) == 0x4c);

struct RouteStep {
    u32 flags;  // 1 ends behind the fork `to` instead of at it, 4 left (else right) at a fork, 0x10 the end
    Ptr<Track> to;
};

struct Drone : Behaviour {
    u8 ownsRoute;
    Ptr<Track> track;         // 0x31, where the waypoints end
    Ptr<Waypoint> way;        // 0x35
    Ptr<RouteStep> route;     // 0x39
    u32 routeLength;
    u32 routeStep;            // 0x41
    Course course;            // 0x45
    Ptr<Behaviour> follower;  // 0x6d, the drone stays ahead of it
};
static_assert(sizeof(Drone) == 0x71);

struct Spider : Behaviour {
    u8 onLeft;
    Ptr<Track> track;
};
static_assert(sizeof(Spider) == 0x35);

struct Stalactite : Behaviour {
    u8 isRoot;       // the part that stays at the ceiling
    i32 floor;
    u32 swing;       // 0x35
    i32 swingSpeed;
};
static_assert(sizeof(Stalactite) == 0x3d);

#pragma pack(pop)

}  // namespace fly

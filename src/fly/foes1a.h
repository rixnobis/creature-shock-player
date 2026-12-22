// The enemies of the first mission's first half, its backdrop, and the player's missiles.
#pragma once
#include "functions.h"

namespace fly::foes1a {

// A behaviour that chases a point keeps this for 0x26bd7.
struct Homing {
    u32 flags;     // 1 = has been close to the goal
    Vec goal;      // 0x4
    i32 distance;  // 0x10
};
struct Steering {  // how fast and how far something may turn; a constant of the program
    i32 limits[10];
};

struct Gun {  // a constant of the program, 0x3d484 fires it
    u32 flags;
    Vec muzzle;
    Vec angle;
    i32 speed;
    i32 interval;  // 0x20
    i32 spread;
    Fn shot;
    Ptr<void> shotData;
};
static_assert(sizeof(Gun) == 0x30);

struct Pilot : Behaviour {  // the ship's behaviour, as far as a missile looks into it
    i32 unknown30[14];
    Ptr<Track> track;  // 0x68, the piece of the canyon it is in
};

struct Missile : Behaviour {
    Ptr<Object> shooter;
    Ptr<Track> track;     // 0x34, second mission only
    Ptr<Collider> walls;  // 0x38, meets the canyon; its shape is `track`
};
static_assert(sizeof(Missile) == 0x3c);

struct Backdrop : Behaviour {  // Saturn and the like: far away, drawn by 0x2cbaf
    Vec place;
    i32 distance;  // 0x3c, it moves by 1 / distance of what the ship does
    i32 twiceDistance;
    i32 size;
    i32 sizeRatio;
};
static_assert(sizeof(Backdrop) == 0x4c);

struct Asteroid : Behaviour {
    Ptr<Collider> rock;  // 0x30, takes shots; the object's own collider hurts the ship
};
static_assert(sizeof(Asteroid) == 0x34);

struct Kamikaze : Behaviour {
    Homing homing;
    i32 unused[5];
};
static_assert(sizeof(Kamikaze) == 0x58);

// A mine layer flies half a circle around an invisible hub and leaves mines on its way.
struct MineLayer : Behaviour {
    i32 sequence;  // 0x30, the view of it on show
    i32 wakeAt;    // 0x34, starts when it is this near
    i32 turnSpeed;
    i32 mineGap;  // 0x3c, angle between two mines
    i32& nextMine() { return reinterpret_cast<i32&>(unknown18); }  // angle at which it drops one
};
static_assert(sizeof(MineLayer) == 0x40);

struct MantaGun;
struct Manta : Behaviour {
    Ptr<MantaGun> gun;  // 0x30, null once they have parted
};
static_assert(sizeof(Manta) == 0x34);

struct MantaGun : Behaviour {  // hangs below a manta, then fights by itself
    Ptr<Manta> manta;
    i32 yaw, pitch;  // 0x34, where it turns to
};
static_assert(sizeof(MantaGun) == 0x3c);

struct Antibody : Behaviour {
    Homing homing;
    i32 unused[5];
};
static_assert(sizeof(Antibody) == 0x58);

struct Fishnet : Behaviour {  // a ring of fishermen around one in the middle, strands of net between them
    i32 radius;
    i32 men;      // 0x34
    i32 ready;    // 0x38, how many have reached their place
    i32 strands;  // 0x3c
    i32 tied;     // 0x40, strands that have reached their other end
};
static_assert(sizeof(Fishnet) == 0x44);

struct Fisherman : Behaviour {
    enum Kind : i32 { Middle, Rim };
    Ptr<Fishnet> net;
    i32 kind;                     // 0x34
    i32 angle, distance;          // 0x38, where he is, from the middle
    i32 goalAngle, goalDistance;  // 0x40, where he should be
};
static_assert(sizeof(Fisherman) == 0x48);

struct NetStrand : Behaviour {  // the start of a strand's record; it is a child of the man at its first end
    Ptr<Fishnet> net;
    Ptr<Fisherman> from, to;
    bool isTied() const { return unknown18 != 0; }  // has reached the other man
};

// What behaviours tell each other: bits of Behaviour::flags. The receiver clears them.
enum Signal : u32 {
    Go = 0x100,          // a manta's gun: drop; a manta: turn away; a net: arrange the men; a man or strand: begin
    Leave = 0x200,       // a manta's gun: its manta is gone; a strand: let go; a man: a strand has arrived
    StrandTorn = 0x400,  // a man: one of his strands has been shot or stretched too far
};

}  // namespace fly::foes1a

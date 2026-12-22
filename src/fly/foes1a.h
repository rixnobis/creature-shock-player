// The records of the first mission's simpler enemies and of its fishermen.
#pragma once
#include "hits.h"
#include "pilot.h"

namespace fly {

using Gun = Weapon;


struct Asteroid : Behaviour {
    Ptr<Collider> rock;  // 0x30, takes shots; the object's own collider hurts the ship
};
static_assert(sizeof(Asteroid) == 0x34);

struct Kamikaze : Behaviour {
    Target homing;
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
    Target homing;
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

struct Strand : Behaviour {  // stretched between two men, a child of the one at its first end
    Ptr<Fishnet> net;
    Ptr<Behaviour> from, to;  // 0x34
    i32 distance;             // 0x3c, between the two men
    i32 reach;                // 0x40
    bool isTied() const { return unknown18 != 0; }  // has reached the other man
};
static_assert(sizeof(Strand) == 0x44);

// What behaviours tell each other: bits of Behaviour::flags. The receiver clears them.
enum Signal : u32 {
    Go = 0x100,          // a manta's gun: drop; a manta: turn away; a net: arrange the men; a man or strand: begin
    Leave = 0x200,       // a manta's gun: its manta is gone; a strand: let go; a man: a strand has arrived
    StrandTorn = 0x400,  // a man: one of his strands has been shot or stretched too far
};

}  // namespace fly

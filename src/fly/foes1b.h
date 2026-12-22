// The records of the first mission's other enemies.
#pragma once
#include "world.h"

namespace fly {

struct Iris : Behaviour {
    i32 brakeDistance;
};

struct Starfish : Behaviour {
    i32 speed;  // 0x30
    i32 rest;   // 0x34, time between two attacks
};

struct Jellyfish : Behaviour {
    i32 interval;           // 0x30, between two rows of its mines
    i32 gap;                // 0x34, between two mines
    Ptr<Behaviour> mines[6];  // 0x38, of the row before
    i32 first, last;        // 0x50, the part of `mines` in use
};
static_assert(sizeof(Jellyfish) == 0x58);

struct JellyMine : Behaviour {
    Ptr<Behaviour> neighbours[2];  // the web is spun to these
    i32 gap;
};

struct JellyWeb : Behaviour {
    Ptr<Behaviour> mine, other;
};

struct Boss : Behaviour {
    Ptr<Collider> gunColliders[2];  // 0x30, left and right
    i32 distance;                   // 0x38, it keeps from the ship
};

// One of the five openings the boss lets smaller enemies out of.
struct BossGateDef {
    enum Kind : u32 { MantaRay, Antibody, Kamikaze } kind;
    u32 most;  // alive at a time
    i32 firstDelay, delay;
    Vec pos, angle;
};
static_assert(sizeof(BossGateDef) == 0x28);
struct BossGate : Behaviour {
    Ptr<BossGateDef> def;  // 0x30
    Ptr<Boss> boss;        // 0x34
    i32 alive;             // 0x38
    i32 size, fullSize;    // 0x3c
};
static_assert(sizeof(BossGate) == 0x44);

}  // namespace fly

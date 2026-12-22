// The player's ship: what drives it, and the display of its shield.
#pragma once
#include "functions.h"

namespace fly {

enum Input : u32 {
    MouseLeft = 1,
    MouseRight = 2,
    MouseUp = 4,
    MouseDown = 8,
    FireButton = 0x40,
    SecondButton = 0x80,
};

// How the ship answers to the mouse. Angles have 16 bits a turn, rates are per second.
struct Steering {
    i32 unknown0[4];
    i32 pitchRate;  // 0x10
    i32 unknown14;
    i32 pitchReturn;  // 0x18, back to level when the mouse is still
    i32 unknown1c;
    i32 rollRate;  // 0x20
    i32 unknown24;
    i32 rollReturn;  // 0x28
    i32 maxRoll;     // 0x2c
    i32 maxPitch;    // 0x30
    i32 unknown34[7];
    i32 slideAcross;  // 0x50, sideways speed out of the yaw angle
    i32 slideUp;      // 0x54, vertical speed out of the pitch angle
};
static_assert(sizeof(Steering) == 0x58);

// The speed of the engine, 0x2000 = normal. A boost goes to `target`, stays for `hold` and comes back to `rest`.
struct Throttle {
    enum : u32 {
        On = 1,
        Phase = 6,
        Changing = 0,
        Returning = 2,
        Holding = 4,
        FullSteering = 0x40,  // steering does not depend on the speed
    };
    u32 flags;
    i32 target;
    i32 speed;
    i32 rest;
    i32 rate;        // 0x10
    i32 returnRate;  // 0x14
    i32 hold;        // 0x18
    i32 holdUntil;   // 0x1c
};
static_assert(sizeof(Throttle) == 0x20);

struct Weapon {
    Fn fire;  // makes a shot, returns its Behaviour
    u32 maxShots;
    i32 interval;
};

struct Player;

struct Controls : Behaviour {
    Ptr<Player> owner;       // 0x30
    Ptr<u32> input;          // 0x34
    Ptr<Steering> steering;  // 0x38
    i32 unused;              // 0x3c
};
static_assert(sizeof(Controls) == 0x40);

struct Weapons : Behaviour {  // `time`: when the next shot may go
    Ptr<Player> owner;        // 0x30
    Ptr<u32> input;           // 0x34
    Ptr<Weapon> weapon;       // 0x38
    i32 shots;                // 0x3c, on their way
};
static_assert(sizeof(Weapons) == 0x40);

struct Player : Behaviour {
    enum : u32 { AtFork = 1, NewTrack = 8 };
    i32 unknown30[2];
    Ptr<Weapons> weapons;      // 0x38
    Ptr<Controls> controls;    // 0x3c
    Throttle throttle;         // 0x40
    Ptr<u32> input;            // 0x60
    Ptr<Collider> wallSensor;  // 0x64, its shape is `track`
    Ptr<Track> track;          // 0x68, the piece of the canyon the ship is in
    u32 trackFlags;            // 0x6c
    i32 forwardSpeed;          // 0x70
    Vec drive;                 // 0x74, the engine's part of the ship's speed
    Vec wind;                  // 0x80, the wind's part
};
static_assert(sizeof(Player) == 0x8c);

struct ChaseCamera : Behaviour {
    i32 unknown30[3];
    i32 distance;          // 0x3c
    Ptr<Object> followed;  // 0x40
    i32 unknown44;
    Vec middle;  // 0x48, of the canyon where the camera is
    Vec goal;    // 0x54, where `middle` is heading
    u32 flags;   // 0x60, 1 = the two speeds below are right
    i32 speedX, speedY;
};
static_assert(sizeof(ChaseCamera) == 0x6c);

struct OverlayEntry {
    Node node;
    Ptr<Object> object;
};

struct ShieldDisplay : Behaviour {
    enum : u32 { Animating, Still };
    Ptr<Collider> shield;  // 0x30
    i32 level;             // 0x34, 0 to 9
};
static_assert(sizeof(ShieldDisplay) == 0x38);

FLY_VAR(u32, pilotInput, 0x75ab4);
FLY_VAR(bool, shipLost, 0x75abc);
FLY_VAR(bool, canyonPassed, 0x75abd);
FLY_VAR(bool, wentLeft, 0x75abe);
FLY_VAR(Ptr<Track>, wayNotTaken, 0x75b8f);
FLY_VAR(Ptr<ChaseCamera>, chaseCamera, 0xc0e50);
FLY_VAR(Ptr<Node>, shipObjects, 0xd7050);
FLY_VAR(Ptr<Node>, cameraSpaceObjects, 0xd2b70);
FLY_VAR(Ptr<Node>, behaviours, 0x754b0);
FLY_VAR(Pool, overlayPool, 0x76a3c);
FLY_VAR(Ptr<Node>, overlay, 0x76a50);
FLY_VAR(Pool, colliderPool, 0x76a60);

// Copies one of the program's names into an object or a behaviour.
inline void setName(char* to, u32 name) {
    const u8* from = mem + name;
    while ((*to++ = char(*from++))) {
    }
}

}  // namespace fly

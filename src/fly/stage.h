// The missions themselves: what they load, the script of the first one, the canyon of the second.
#pragma once
#include "functions.h"

namespace fly {

enum Mission { Asteroids = 0, Canyon = 1 };

// ---- A whole mission ----

bool beginMission(i32 mission);  // false: there is no such mission
bool missionFrame();             // false: the mission is over, nothing was drawn
bool endMission();               // true: the ship came through

// What lies behind the canyon. It shifts as the ship moves and turns.
struct Backdrop {
    i32 width, height;
    char file[0x40];
    i32 farX, farY;  // 0x48, places of the camera at which it has shifted all the way
    i32 horizon;
    i32 shiftY;
    i32 margin;               // 0x58
    i32 perPitch, perYaw;     // 0x5c, pixels for 8 degrees
    i32 centre;               // 0x64, of the screen
    i32 smallestX;    // 0x68
    i32 largestX;     // 0x6c, of the picture's column at the left of the screen
    i32 shownWidth;   // 0x70
    i32 shownHeight;  // 0x74
    Picture picture;
    i32 unknown80;
    i32 offsetX, offsetY;  // 0x84
    i32 middleX;           // 0x8c, largestX and the two above it follow from width and margin
    i32 shiftX;            // 0x90
    i32 ready;
};
static_assert(sizeof(Backdrop) == 0x98);

// ---- Lists of what a mission or a wave needs from disk ----

FLY_VAR(i32, assetOwner, 0x75328);  // handed to the asset functions, which ignore it

// ---- The script language ----

// A script is a list of words. A command word has its code in the top byte; expressions follow it.
struct Script : Behaviour {
    Ptr<u32> at;    // 0x30, the command to run
    Ptr<u32> mark;  // 0x34, where the loop it is in starts. There is only one: loops do not nest
    i32 rounds;     // 0x38, of a counted loop
    i32 until;      // 0x3c, end of a wait
    i32 variables[10];
};
static_assert(sizeof(Script) == 0x68);

// The form the waves had before the scripts: a row of patterns, each making objects at intervals. Nothing uses it.
struct Pattern {
    Fn make;  // makes one object; 0 ends a row
    Ptr<Asset> assets;
    i32 delay;     // before the first
    i32 interval;  // between two
    i32 duration;
    u32 most;  // alive at the same time
};
struct PatternPlayer : Behaviour {  // unknown18 counts the objects alive
    Ptr<Pattern> pattern;
    i32 next;
    i32 end;
};
static_assert(sizeof(PatternPlayer) == 0x3c);
struct PatternRow : Behaviour {
    Ptr<Pattern> pattern;
    Ptr<Pattern> first;
};
static_assert(sizeof(PatternRow) == 0x38);

// ---- The canyon ----

struct SpawnKind {
    u32 flags;  // 1 model, 2 sprite
    Ptr<void> def;
    i32 unknown8;
    Fn start;
};

FLY_VAR(Ptr<Track>, canyonStart, 0x8ee20);
FLY_VAR(Ptr<Object>, canyonObjects, 0x10d07c);  // the pieces in view

// The head of any list as a list of nodes.
template <class T>
Ptr<Node>* listOf(Ptr<T>& head) {
    return reinterpret_cast<Ptr<Node>*>(&head);
}

}  // namespace fly

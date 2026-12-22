// A level's map: BIN/_LEVn.B32 (what can happen at each node) and LEVELn.POS (where each video is).
//
//   .POS: 1024 u32 offsets into LEVELn.DAT, 0xffffffff for none.
//   .B32: entries of {u16 op, u16 param, i32 operand}; a node is a run of them up to op 0. A link to a node
//         is its byte offset in the file, and 0xffff means "back to where we came from".
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "data.h"

namespace op {
enum : uint16_t {
    End = 0x0000,          // param: facing and threat nibbles; operand: flag that has to be set for the threat
    Scene = 0x0001,        // play a video with no controls
    LevelDone = 0x0003,
    Tune = 0x0004,
    Play = 0x0100,         // play a video
    Zone = 0x0101,         // 0x101-0x140: taken when the player clicks that part of the screen
    MonsterHealth = 0x0200,
    MonsterDamage = 0x0201,
    MonsterLimit = 0x0202,  // health at which a target is beaten; 0xff for never
    MonsterGone = 0x0203,
    MonsterHeal = 0x0204,
    MonsterMask = 0x0205,
    Vary = 0x0300,          // the least played of these is taken
    IfDead = 0x0301,        // and that is the end of the level
    IfBeaten = 0x0302,
    IfDeadNow = 0x0303,     // goes on to a last film; drops a waiting click
    Fail = 0x0304,
    ShootStage = 0x0305,
    IfBeaten0 = 0x0310,     // 0x310-0x313: that target was beaten
    IfBeatenEnd = 0x0314,
    SkipIfSet = 0x0600,
    SkipIfClear = 0x0601,
    SetFlag = 0x0602,
    SetTimer = 0x0604,
    IfTimer = 0x0605,
    PickUp = 0x0606,
    Ambush = 0x0607,        // two entries: from now on, video A may turn into video B and jump elsewhere
    AmbushReturn = 0x0608,
};
}

class Graph {
  public:
    struct Entry {
        uint16_t op = 0;
        int16_t param = 0;
        int32_t operand = 0;
    };

    bool load(const GameData& d, int level);
    Entry at(uint32_t node, int index = 0) const;
    bool valid(uint32_t offset) const { return offset % 8 == 0 && (size_t)offset + 8 <= b32_.size(); }
    uint32_t size() const { return (uint32_t)b32_.size(); }
    uint32_t video(int index) const { return index >= 0 && index < (int)pos_.size() ? pos_[index] : 0xffffffffu; }

    uint32_t zones(uint32_t node) const;  // the low bytes of the node's zone entries, or-ed
    // Which of those zones a point is in: 0x101-0x140, or 0.
    static uint32_t zoneAt(int x, int y, uint32_t zones);

    std::string describe(uint32_t node) const;

  private:
    Bytes b32_;
    std::vector<uint32_t> pos_;
};

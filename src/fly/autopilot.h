// Flies the ship instead of a person. For tests: it goes after what can be shot, gets out of the way of what comes
// close, and takes the branches of the canyon that lead to its end.
#pragma once
#include "mem.h"

namespace fly {

struct Steer {
    int x = 0, y = 0;  // -1, 0, 1
    bool fire = false;
};

// One for each mission that is flown.
class Autopilot {
  public:
    Steer steer();
    void keepShieldUp();

  private:
    // The way around something that stands in the canyon.
    struct Detour {
        i32 farthest = 0, waited = 0, around = 0, tries = 0, side = 1;
    } detour_;
    i32 fullShield_ = 0;
};

}  // namespace fly

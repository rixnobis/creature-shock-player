#pragma once
#include "mem.h"

namespace fly {

struct Steer {
    int x = 0, y = 0;  // -1, 0, 1
    bool fire = false;
};
Steer autopilot();
void keepShieldUp();

}  // namespace fly

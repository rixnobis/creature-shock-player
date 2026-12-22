// Plays from a list of actions instead of a person, and saves pictures on the way. For tests: with it the
// player needs no window and no sound card.
//
//   # frame action
//   100 click 160 100     press and release the left button there
//   120 right 160 100     the same with the right one
//   130 hold right 80 90  keep a button (left, right, none) down from here on
//   140 bomb
//   150 key
//   160 save out.ppm
//   170 quit
//
// In the light-gun scenes 160 100 leaves the sight where it is, and anything else moves it by the difference.
#pragma once
#include <string>
#include <vector>

#include "host.h"

class ScriptRobot : public Robot {
  public:
    bool load(const std::string& path);
    void frame(Host& host, Mouse& mouse, bool& bomb, bool& key) override;

  private:
    struct Action {
        int frame;
        std::string what, arg;
        int x, y;
    };
    std::vector<Action> actions_;
    size_t next_ = 0;
    int frame_ = 0;
    Mouse held_;
};

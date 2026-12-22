#include "robot.h"

#include <fstream>
#include <sstream>

bool ScriptRobot::load(const std::string& path) {
    std::ifstream f(path);
    if (!f) return false;
    std::string text;
    while (std::getline(f, text)) {
        std::istringstream in(text);
        Action a{0, "", "", 160, 100};
        if (!(in >> a.frame >> a.what)) continue;
        if (a.what == "hold" || a.what == "save") in >> a.arg;
        in >> a.x >> a.y;
        actions_.push_back(a);
    }
    return true;
}

void ScriptRobot::frame(Host& host, Mouse& mouse, bool& bomb, bool& key) {
    frame_++;
    mouse = held_;
    for (; next_ < actions_.size() && actions_[next_].frame <= frame_; next_++) {
        const Action& a = actions_[next_];
        if (a.what == "save") {
            host.savePicture(a.arg);
        } else if (a.what == "quit") {
            throw Quit{};
        } else if (a.what == "bomb") {
            bomb = true;
        } else if (a.what == "key") {
            key = true;
        } else {
            held_.x = mouse.x = a.x;
            held_.y = mouse.y = a.y;
            if (a.what == "click") mouse.left = true;
            if (a.what == "right") mouse.right = true;
            if (a.what == "hold") {
                held_.left = mouse.left = a.arg == "left";
                held_.right = mouse.right = a.arg == "right";
            }
        }
    }
}

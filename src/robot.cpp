#include "robot.h"

#include <algorithm>
#include <fstream>
#include <sstream>

bool writeWavHeader(FILE* f, uint32_t frames) {
    uint32_t bytes = frames * 4;
    const uint32_t header[11] = {0x46464952, bytes + 36, 0x45564157,   0x20746d66, 16,         0x00020001,
                                 MIX_RATE,   MIX_RATE * 4, 0x00100004, 0x61746164, bytes};
    return std::fwrite(header, 1, sizeof header, f) == sizeof header;
}

bool Recorder::open(const std::string& folder) {
    folder_ = folder + "/";
    sound_ = std::fopen((folder_ + "sound.wav").c_str(), "wb");
    times_ = std::fopen((folder_ + "times.txt").c_str(), "w");
    return sound_ && times_ && writeWavHeader(sound_, 0);
}

Recorder::~Recorder() { close(); }

bool Recorder::close() {
    if (sound_) {
        ok_ &= std::fseek(sound_, 0, SEEK_SET) == 0 && writeWavHeader(sound_, written_);
        ok_ &= std::fclose(sound_) == 0;
    }
    if (times_) ok_ &= std::fclose(times_) == 0;
    sound_ = times_ = nullptr;
    return ok_;
}

bool Recorder::frame(Host& host) {
    double now = host.time();
    int n = (int)(now * MIX_RATE / 1000) - (int)(last_ * MIX_RATE / 1000);
    last_ = now;
    if (n > 0) {
        std::vector<int16_t> pcm((size_t)n * 2, 0);
        host.audio.render(pcm.data(), n);
        ok_ &= std::fwrite(pcm.data(), 4, (size_t)n, sound_) == (size_t)n;
        written_ += (uint32_t)n;
    }
    char name[16];
    std::snprintf(name, sizeof name, "%05d.ppm", ++frame_);
    ok_ &= host.savePicture(folder_ + name) && std::fprintf(times_, "%.3f\n", now) > 0;
    return ok_;
}

void AutoRobot::walk(LevelRun& l, Mouse& m) {
    struct Spot {
        uint32_t zone;
        int x, y;
    };
    static constexpr Spot SPOTS[] = {{0x101, 200, 100}, {0x102, 5, 100},  {0x104, 310, 100}, {0x108, 120, 100},
                                     {0x110, 200, 100}, {0x120, 100, 4}, {0x140, 100, 195}};
    bool again = l.node != at_ || l.frame < seen_;
    at_ = l.node;
    seen_ = l.frame;
    if (!again && chosen_) {
        m = {x_, y_, true, false};
        return;
    }
    const Spot* pick = nullptr;
    int fewest = 1 << 30;
    for (const Spot& s : SPOTS) {
        if (Graph::zoneAt(s.x, s.y, l.zones) != s.zone) continue;
        if (int n = taken_[{l.node, s.zone}]; n < fewest) {
            fewest = n;
            pick = &s;
        }
    }
    chosen_ = pick != nullptr;
    if (!pick) return;
    m = {x_ = pick->x, y_ = pick->y, true, false};
    taken_[{l.node, pick->zone}]++;
}

void AutoRobot::frame(Host& host, Mouse& mouse, bool& bomb, bool& key) {
    if (recorder_ && !recorder_->frame(host)) throw Quit{};
    mouse = {};
    LevelRun* l = *level_;
    if (++frame_ > frames_) {
        if (l)
            std::printf("stopped at %04x after %zu choices, %d shots, %d hits\n", l->node, taken_.size(),
                        l->player.shots, l->player.hits);
        throw Quit{};
    }
    if (!l) {
        key = mouse.left = frame_ % 20 == 0;
        if (*missionMenu_) mouse.y = 150;
        return;
    }
    if (!l->interactive) {
        mouse.right = true;
        return;
    }
    if (l->fight == 2) {
        if (!l->aim) return;
        mouse.x = 160 + std::clamp(l->aimX, -40, 40);
        mouse.y = 100 + std::clamp(l->aimY, -40, 40);
        mouse.left = std::abs(l->aimX) < 25 && std::abs(l->aimY) < 25;
        mouse.right = !mouse.left && l->player.ammo > 16;
        return;
    }
    if (l->fight == 1) {
        for (const Fmv::Target& t : l->fmv.targets()) {
            if (!t.bits) continue;
            int nearest = 1 << 30;
            for (int y = t.y; y < t.y + t.h; y++)
                for (int x = t.x; x < t.x + t.w; x++) {
                    int dx = x - t.x - t.w / 2, dy = y - t.y - t.h / 2, d = dx * dx + dy * dy;
                    if (d >= nearest || !t.hit(x, y) || Graph::zoneAt(x, y, l->zones) != 0) continue;
                    nearest = d;
                    mouse = {x, y, true, false};
                }
            if (mouse.left) return;
        }
        mouse.right = l->player.ammo > 8;
        // Turning away as a target falls loses the kill until the next hit, so most videos are left alone.
        if (l->video != fightVideo_) fightVideos_++;
        fightVideo_ = l->video;
        if (fightVideos_ % 6 == 0) walk(*l, mouse);
        return;
    }
    if (l->player.health * 4 < l->player.maxHealth && l->player.bombs > 0) bomb = true;
    if (l->frame > 5) walk(*l, mouse);
}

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
            ok &= host.savePicture(a.arg);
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

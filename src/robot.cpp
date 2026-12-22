#include "robot.h"

#include "flight.h"

#include <algorithm>
#include <bitset>
#include <deque>
#include <set>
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

int wayOut(const LevelRun& l) {
    using Flags = std::bitset<256>;
    struct State {
        uint32_t node;
        Flags flags;
        bool leaving;
        int first;  // -1 for where we are
    };
    auto key = [](const State& s) {
        return std::make_tuple(s.node, s.leaving, s.flags.to_string());
    };
    State start{l.node, {}, l.leaving, -1};
    for (size_t i = 0; i < l.flags.size() && i < start.flags.size(); i++) start.flags[i] = l.flags[i] != 0;
    std::deque<State> todo{start};
    std::set<decltype(key(start))> seen{key(start)};
    constexpr size_t LIMIT = 100000;
    while (!todo.empty() && seen.size() < LIMIT) {
        State s = todo.front();
        todo.pop_front();
        // As LevelRun::scan(), but following everything that may be taken.
        std::vector<std::pair<int, uint32_t>> ways;
        bool done = false;
        for (int i = 0;; i++) {
            Graph::Entry e = l.graph.at(s.node, i);
            size_t p = (uint16_t)e.param & 0xff;
            if (e.op == op::End) break;
            if (e.op == op::SkipIfSet || e.op == op::SkipIfClear) {
                i += s.flags[p] == (e.op == op::SkipIfSet);
            } else if (e.op == op::SetFlag) {
                s.flags[p] = (uint16_t)e.operand != 0;
            } else if (e.op == op::Ambush || e.op == op::AmbushReturn) {
                i++;
            } else if (e.op == op::LevelDone) {
                if (l.level != 2 || s.leaving) done = true;
                s.leaving = true;
            } else if (e.op == op::Scene || e.op == op::Play || e.op == op::ShootStage) {
                ways = {{0, (uint32_t)e.operand}};  // over whatever came before it
            } else if (e.op > op::Play && e.op <= 0x140) {
                // Of two entries for the same part of the screen, the first gets the click.
                if (std::ranges::find(ways, (int)e.op, &std::pair<int, uint32_t>::first) == ways.end())
                    ways.push_back({e.op, (uint32_t)e.operand});
            } else if (e.op == op::Vary || e.op == op::IfBeaten || e.op == op::IfTimer ||
                       (e.op >= op::IfBeaten0 && e.op <= op::IfBeatenEnd)) {
                ways.push_back({0, (uint32_t)e.operand});
            }
        }
        if (done) return std::max(s.first, 0);
        for (auto [click, to] : ways) {
            if (to == 0xffff) to = l.returnNode;
            State n{to, s.flags, s.leaving, s.first < 0 ? click : s.first};
            if (l.graph.valid(to) && seen.insert(key(n)).second) todo.push_back(n);
        }
    }
    return -1;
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
    if (!again) return;
    const Spot* pick = nullptr;
    int fewest = 1 << 30;
    way_ = wayOut(l);
    lost_ += way_ < 0;
    chosen_ = false;
    if (way_ == 0 && !l.fight) return;
    for (const Spot& s : SPOTS) {
        if (Graph::zoneAt(s.x, s.y, l.zones) != s.zone || (way_ > 0 && (int)s.zone != way_)) continue;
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
            std::printf("stopped at %04x after %zu choices (%d without a way), %d shots, %d hits\n", l->node,
                        taken_.size(), lost_, l->player.shots, l->player.hits);
        throw Quit{};
    }
    if (!l && flightPilot(mouse, unhurt)) {
        if (loser) mouse = {};
        return;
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
    if (l->fight && loser) return;
    if (l->fight && l->player.health * 2 < l->player.maxHealth && l->player.bombs > 0 && frame_ % 30 == 0) bomb = true;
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
        mouse.right = l->player.ammo > 0 && l->fmv.damage() > 0;
        // Turning away as a target falls loses the kill until the next hit, so most videos are left alone.
        if (l->video != fightVideo_ || l->frame < fightFrame_) fightVideos_++;
        fightVideo_ = l->video;
        fightFrame_ = l->frame;
        if (fightVideos_ % 6 == 0) walk(*l, mouse);
        return;
    }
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

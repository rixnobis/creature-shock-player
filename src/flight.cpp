// Between the player and src/fly, where the flying missions themselves are.
#include "flight.h"

#include <algorithm>
#include <map>
#include <optional>
#include <stdexcept>

#include "fly/autopilot.h"
#include "fly/machine.h"
#include "fly/stage.h"

namespace {

class Player : public fly::Machine {
  public:
    explicit Player(Host& host) : host_(host) {}

    fly::File file(int directory, const char* name) override {
        std::string path = std::string(directory == 0x13 ? "VOC/" : "FLY/") + name;
        auto [i, fresh] = files_.try_emplace(path);
        if (fresh && !host_.data.load(path, i->second)) throw std::runtime_error("missing file: " + path);
        return {i->second.data(), (uint32_t)i->second.size()};
    }
    void sound(const fly::u8* voc, int priority, bool loop) override {
        Sound& s = sounds_[voc];
        // A VOC file: 0x1a bytes of header, then one block with its length, and a byte to end the file.
        if (!s) s = std::make_shared<Bytes>(voc, voc + 0x1a + 4 + (voc[0x1b] | voc[0x1c] << 8 | voc[0x1d] << 16) + 4);
        host_.audio.play(s, priority, loop);
    }
    void stopSounds() override { host_.audio.stopSounds(); }
    void cd(int disc, int track) override {
        if (disc != 0)
            host_.audio.playCd(disc, track);
        else
            host_.audio.stopCd();
    }
    uint32_t mouse(int& x, int& y) override {
        Mouse m = host_.held();
        x = m.x - 160;
        y = m.y - 100;
        // The missions only look at the direction. The original has no keys for it.
        auto held = [&](SDL_Scancode key) { return host_.keyDown(key) ? 20 : 0; };
        x += held(SDL_SCANCODE_RIGHT) - held(SDL_SCANCODE_LEFT);
        y += held(SDL_SCANCODE_DOWN) - held(SDL_SCANCODE_UP);
        if (host_.keyDown(SDL_SCANCODE_SPACE)) m.left = true;
        return (m.left ? 1u : 0u) | (m.right ? 2u : 0u);
    }
    void readPalette(fly::u8* rgb) override { std::copy(host_.scr.dac.begin(), host_.scr.dac.end(), rgb); }
    void palette(const fly::u8* rgb) override { std::copy_n(rgb, host_.scr.dac.size(), host_.scr.dac.begin()); }
    void fadeOut(const fly::u8* rgb) override {
        Palette p;
        std::copy_n(rgb, p.size(), p.begin());
        host_.fadeOut(p);
    }

  private:
    Host& host_;
    std::map<std::string, Bytes> files_;
    std::map<const fly::u8*, Sound> sounds_;
};

std::optional<fly::Autopilot> pilot;  // while a mission is under way
int frames = 0;

struct Captured {
    Host& host;
    explicit Captured(Host& h) : host(h) {
        host.captureMouse(true);
        host.clickSounds(false);
    }
    ~Captured() {
        pilot.reset();
        host.captureMouse(false);
        host.clickSounds(true);
        host.audio.stopSounds();
        host.audio.stopCd();
    }
};

}  // namespace

bool flightAvailable(const Program& program, const GameData& data) {
    return program.ok() && data.exists("FLY/LEVEL1.PAL") && data.exists("FLY/LEVEL2.PAL");
}

bool runFlight(Host& host, const Program& program, int stage, int difficulty) {
    Player machine(host);
    Captured captured(host);
    fly::boot(program.image().data(), (uint32_t)program.image().size(), &machine);
    fly::difficulty = difficulty;
    host.setRate(30);
    fly::beginMission(stage);
    pilot.emplace();
    frames = 0;
    while (fly::missionFrame()) {
        std::copy_n(fly::backbuffer.get(), host.scr.px.size(), host.scr.px.begin());
        host.show();
        frames++;
    }
    const bool won = fly::endMission();
    host.scr.clear();  // the videos of the story leave its edges alone
    return won;
}

bool flightPilot(Mouse& mouse, bool unhurt) {
    if (!pilot) return false;
    if (unhurt) pilot->keepShieldUp();
    fly::Steer s = pilot->steer();
    mouse = {160 + s.x * 20, 100 + s.y * 20, s.fire && frames % 4 != 0, false};
    return true;
}

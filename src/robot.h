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
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "host.h"
#include "level.h"

bool writeWavHeader(FILE* f, uint32_t frames);  // 16-bit stereo at MIX_RATE

// Saves every frame, and the sound that goes with it: 00001.ppm and on, sound.wav, and times.txt with when
// each frame is shown.
class Recorder {
  public:
    ~Recorder();
    bool open(const std::string& folder);
    bool frame(Host& host);
    bool close();  // false when anything could not be written

  private:
    std::string folder_;
    FILE* sound_ = nullptr;
    FILE* times_ = nullptr;
    int frame_ = 0;
    double last_ = 0;
    uint32_t written_ = 0;
    bool ok_ = true;
};

// The shortest way from where the player is to the end of the level, as if every fight were won. Returns the
// part of the screen to click for its first step (0x101-0x140), 0 when that step needs no click, -1 when
// there is no way.
int wayOut(const LevelRun& l);

// Plays by itself: skips the story, goes for the end of the level, shoots what it sees. Where it finds no way it
// takes the one it has taken least.
class AutoRobot : public Robot {
  public:
    AutoRobot(LevelRun** level, const bool* missionMenu, int frames, Recorder* recorder)
        : level_(level), missionMenu_(missionMenu), frames_(frames), recorder_(recorder) {}
    void frame(Host& host, Mouse& mouse, bool& bomb, bool& key) override;
    bool unhurt = false;  // the shield of the flying missions stays up: only a good pilot gets to their ends
    bool loser = false;  // never fires nor hides: the endings of a lost level need testing too

  private:
    LevelRun** level_;
    const bool* missionMenu_;  // on the screen: its Play is lower than the title's
    int frames_, frame_ = 0;
    Recorder* recorder_;
    std::map<std::pair<uint32_t, uint32_t>, int> taken_;
    int lost_ = 0;  // choices made without knowing a way
    // The choice for the place the player is getting to; made once each time.
    uint32_t at_ = 0xffffffff;
    int fightVideo_ = -1, fightFrame_ = 0, fightVideos_ = 0, way_ = 0;
    int seen_ = 0, x_ = 0, y_ = 0;
    bool chosen_ = false;
    void walk(LevelRun& l, Mouse& m);
};

class ScriptRobot : public Robot {
  public:
    bool ok = true;  // every picture was saved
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

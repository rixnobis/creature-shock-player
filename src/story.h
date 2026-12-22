// Everything around the levels: the story's videos, the menus, the briefings, the statistics, the credits.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "host.h"
#include "level.h"
#include "program.h"

struct Settings {
    int difficulty = 0;  // 0 easy, 1 medium, 2 hard
    int checkpoint = 0;  // missions finished so far, 0-4
    int sound = 15, music = 15;
    int language = 0;  // BRIEF/BRIEF.000 to .005; French is 1 and German 2, and these two are also spoken
    MusicDevice device = MusicDevice::SoundBlaster;
    std::string soundFont;
    bool squarePixels = false;
    int map = 0;  // LevelMap::Mode
    std::vector<std::string> folders;  // where the game files are

    void load(const std::string& path);
    void save(const std::string& path) const;
};

class Story {
  public:
    Story(Host& host, const Program& program, Settings& settings) : host_(host), program_(program), set_(settings) {}

    void play();               // the whole game, from the first logo; never returns
    void mission(int first);   // from mission 1-5 until the player loses or the game ends

    bool video(const std::string& name, bool silent = false);  // one .AVS file; true when the player ended the sequence
    bool reel(int n);                     // INTRO/INTn_0.AVS and on; true when the player ended it
    void ending(int n);

    int titleMenu();    // 1 play, 2 options, 0 nobody there
    int missionMenu();  // 1-5, or 0
    void optionsMenu();
    void briefing(int n);
    void statistics(int level, const LevelStats& s);
    void credits();

    bool inMissionMenu = false;
    std::function<void()> save;                 // called when the settings change
    std::function<void(LevelRun*)> onLevel;     // a level starts, or with null, ends

  private:
    Host& host_;
    const Program& program_;
    Settings& set_;
    int mission_ = 1;
    std::vector<Image> font_;
    std::vector<std::string> lines_;
    Palette before_{};  // colours outside the menu, put back at its end

    bool openScreen(const std::string& picture, Image& back, Palette& pal);
    void closeScreen(const Palette& pal);
    void menu(const std::string& picture, const std::function<bool(const Mouse&)>& click,
              const std::function<void()>& text);
    void loadText();
    void write(bool big, int x, int y, const std::string& s);
    const std::string& line(size_t i) const;
};

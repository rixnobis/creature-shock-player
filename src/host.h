// The machine the game runs on: window, clock, mouse, keyboard. The game code is written as the original is,
// as loops that show a frame and wait; Host keeps the window and its menus alive inside show().
#pragma once
#include <SDL3/SDL.h>

#include <functional>
#include <memory>
#include <string>

#include "audio.h"
#include "image.h"

struct Quit {};    // thrown when the window closes
struct Leave {};   // thrown when the player goes back to the launcher

struct Mouse {
    int x = 160, y = 100;
    bool left = false, right = false;
    bool any() const { return left || right; }
};

// Plays the game instead of a person: fills in the mouse and keys for the next frame.
class Robot {
  public:
    virtual ~Robot() = default;
    virtual void frame(class Host& host, Mouse& mouse, bool& bomb, bool& key) = 0;
};

class Host {
  public:
    Host(const GameData& data, Audio& audio) : data(data), audio(audio) {}
    ~Host();
    bool openWindow();
    // No window and no waiting: time passes one period per frame.
    void runHeadless(Robot* robot) { robot_ = robot; }

    const GameData& data;
    Audio& audio;
    Screen scr;

    void setRate(int hz) { period_ = 1000.0 / hz; }
    void show();  // waits out the frame, then puts the screen up

    void fadeOut(const Palette& pal);
    void fadeIn(const Palette& pal);

    Mouse held();     // position and buttons as they are
    Mouse clicked();  // position, and the buttons pressed since the last look
    void clickSounds(bool on) { clickSounds_ = on; }
    void captureMouse(bool on);  // on: held() reports movement since the last look, as an offset from 160, 100

    bool keyDown(SDL_Scancode key) const { return win_ && SDL_GetKeyboardState(nullptr)[key]; }
    bool takeKey();   // any key, for the story scenes
    bool takeBomb();  // space, or the middle button
    void flushInput();

    void flashHurt() { hurt_ = 2; }
    void flashShield() { shield_ = 2; }
    void endFlash();

    uint32_t millis() const { return (uint32_t)(clock_ - paused_); }  // stands still while paused
    double time() const { return clock_; }  // milliseconds
    int random();  // the game's own generator, 0-32767
    void seed(uint32_t s) { rng_ = s; }

    // Interface
    std::function<void()> menus;   // extra menus in the bar
    std::function<void()> panels;  // extra windows
    bool showDebug = false;
    bool running() const { return game_; }
    void drawIdle();  // one interface frame while no game is running
    void reset();     // forget what the game that was left had going on
    void toggleSound();
    void toggleMusic();
    void applyVolumes();
    int soundVolume = 15, musicVolume = 15;
    void setVolumes(int sound, int music);  // also turns both back on
    bool squarePixels = false;
    // Part of the window kept free at the right of the picture, 0 to 1. The window grows and shrinks with it.
    void setSide(float share);
    float side() const { return side_; }
    std::function<void()> onTab;

    bool savePicture(const std::string& path) const;  // binary PPM

  private:
    SDL_Window* win_ = nullptr;
    SDL_Renderer* ren_ = nullptr;
    SDL_Texture* tex_ = nullptr;
    Robot* robot_ = nullptr;

    double period_ = 1000.0 / 15, clock_ = 0;
    double due_ = 0, paused_ = 0;
    Mouse now_, latched_;
    float dx_ = 0, dy_ = 0;
    bool captured_ = false, clickSounds_ = true;
    bool key_ = false, bomb_ = false, pauseKey_ = false;
    bool leaving_ = false, quitting_ = false;
    bool soundOff_ = false, musicOff_ = false;
    Sound click_;
    int hurt_ = 0, shield_ = 0, flash_ = 0;
    Palette saved_{};
    uint32_t rng_ = 1;

    bool windowed_ = false, game_ = false;
    float imgX_ = 0, imgY_ = 0, imgW_ = 0, imgH_ = 0;
    float barHeight_ = 0, side_ = 0;
    bool wide_ = false;  // the window was made wider for the side
    int narrowWidth_ = 0, wideWidth_ = 0;
    bool barShown_ = false;

    void stepFlash();
    void pump();
    void drawFrame(bool game);
    void waitUntil(double t);
    void check();
    void placeMouse(float x, float y);
};

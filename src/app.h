#pragma once

#include "fmv.h"
#include <SDL3/SDL.h>

struct PlayerShell {
    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    SDL_Texture* tex = nullptr;
    SDL_AudioStream* audio = nullptr;

    bool init(int initialAudioRate = 22222);
    ~PlayerShell();

    PlayerShell() = default;
    PlayerShell(const PlayerShell&) = delete;
    PlayerShell& operator=(const PlayerShell&) = delete;
};

struct AppInput {
    bool fired = false;
    bool bomb = false;
    bool shieldHeld = false;
    bool quit = false;
    float x = 160;
    float y = 100;
};

class App {
  public:
    bool init(int initialAudioRate = 22222);
    void beginFrame();
    void quit();

    bool running() const { return running_; }
    const AppInput& input() const { return input_; }
    PlayerShell& shell() { return shell_; }
    const PlayerShell& shell() const { return shell_; }

    template <typename Tick>
    void loop(Tick&& tick) {
        while (running_) {
            beginFrame();
            if (!running_) break;
            if (!tick(*this)) break;
        }
    }

  private:
    PlayerShell shell_;
    AppInput input_;
    bool running_ = true;
};

void pushFmvAudio(SDL_AudioStream* audio, Fmv& fmv);
void tintDamage(uint8_t* rgba);
void uploadFrame(SDL_Renderer* ren, SDL_Texture* tex, const uint8_t* rgba);
void paceFrame(Uint64& next, double frame_ms);
int playStandalone(Fmv& fmv);

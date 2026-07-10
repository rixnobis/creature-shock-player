#pragma once

#include <SDL3/SDL.h>

#include "fmv.h"
#include "imgui.h"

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
    void uploadFrame(SDL_Renderer* ren, SDL_Texture* tex, const uint8_t* rgba);
    void quit();

    bool running() const { return m_running; }
    const AppInput& input() const { return m_input; }
    PlayerShell& shell() { return m_shell; }
    const PlayerShell& shell() const { return m_shell; }

    template <typename Tick>
    void loop(Tick&& tick) {
        while (m_running) {
            beginFrame();
            if (!m_running) break;
            if (!tick(*this)) break;
        }
    }

  private:
    PlayerShell m_shell;
    AppInput m_input;
    ImVec4 m_background_color = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);
    bool m_running = true;
    bool m_show_demo_window = true;
};

void pushFmvAudio(SDL_AudioStream* audio, Fmv& fmv);
void tintDamage(uint8_t* rgba);
void paceFrame(Uint64& next, double frame_ms);
int playStandalone(Fmv& fmv);

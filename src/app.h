#pragma once

#include <SDL3/SDL.h>

#include <functional>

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
    void endFrame();
    void quit();

    bool running() const { return m_running; }
    bool& showDebug() { return m_show_debug; }  // bound by the menu item and the window close box
    // Extra menu(s) the current mode/launcher adds to the main menu bar (built inside beginFrame,
    // alongside the always-present System menu). Cleared with a null hook.
    void setMenuHook(std::function<void()> h) { m_menu_hook = std::move(h); }
    const AppInput& input() const { return m_input; }
    PlayerShell& shell() { return m_shell; }
    const PlayerShell& shell() const { return m_shell; }

    template <typename Tick>
    void loop(Tick&& tick) {
        while (m_running) {
            beginFrame();
            // tick draws the game content into the (already-cleared) frame;
            // endFrame overlays ImGui and presents. Both always run so the
            // ImGui NewFrame/Render pair stays balanced even on the exit frame.
            bool keepGoing = m_running && tick(*this);
            endFrame();
            if (!keepGoing) break;
        }
    }

  private:
    PlayerShell m_shell;
    AppInput m_input;
    ImVec4 m_background_color = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);
    bool m_running = true;
    std::function<void()> m_menu_hook;    // launcher/mode menus appended to the bar
    bool m_show_demo_window = false;
    bool m_show_debug = false;            // toggled from the System menu (game internals panel)
    bool m_game_windowed = false;         // toggled from the System menu
    ImVec2 m_game_img_pos = ImVec2(0, 0);   // screen rect of the game image when windowed,
    ImVec2 m_game_img_size = ImVec2(0, 0);  // used to remap the mouse into 160x100 game space
};

void pushFmvAudio(SDL_AudioStream* audio, Fmv& fmv);
void tintDamage(uint8_t* rgba);
void paceFrame(Uint64& next, double frame_ms);
int playStandalone(App& app, Fmv& fmv);

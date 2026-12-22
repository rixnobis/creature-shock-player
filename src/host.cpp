#include "host.h"

#include <algorithm>
#include <cstdio>

#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"

namespace {

uint8_t wide(uint8_t v) { return (uint8_t)(v << 2 | v >> 4); }

}  // namespace

bool Host::openWindow() {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        return false;
    }
    float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (!SDL_CreateWindowAndRenderer("Creature Shock", 960, 740, SDL_WINDOW_RESIZABLE, &win_, &ren_)) {
        SDL_Log("SDL_CreateWindowAndRenderer: %s", SDL_GetError());
        return false;
    }
    SDL_SetRenderVSync(ren_, 1);
    tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, Screen::W, Screen::H);
#if SDL_VERSION_ATLEAST(3, 4, 0)
    SDL_SetTextureScaleMode(tex_, SDL_SCALEMODE_PIXELART);
#else
    SDL_SetTextureScaleMode(tex_, SDL_SCALEMODE_NEAREST);
#endif

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NoMouseCursorChange;
    io.IniFilename = nullptr;
    ImGui::StyleColorsDark();
    ImGui::GetStyle().ScaleAllSizes(scale);
    ImGui::GetStyle().FontScaleDpi = scale;
    ImGui_ImplSDL3_InitForSDLRenderer(win_, ren_);
    ImGui_ImplSDLRenderer3_Init(ren_);
    return true;
}

Host::~Host() {
    if (ImGui::GetCurrentContext()) {
        ImGui_ImplSDLRenderer3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }
    if (tex_) SDL_DestroyTexture(tex_);
    if (ren_) SDL_DestroyRenderer(ren_);
    if (win_) SDL_DestroyWindow(win_);
}

int Host::random() {
    rng_ = rng_ * 0x41c64e6d + 0x3039;
    return rng_ >> 16 & 0x7fff;
}

// ---- events ----

void Host::placeMouse(float x, float y) {
    if (imgW_ <= 0) return;
    now_.x = std::clamp((int)((x - imgX_) / imgW_ * Screen::W), 0, Screen::W - 1);
    now_.y = std::clamp((int)((y - imgY_) / imgH_ * Screen::H), 0, Screen::H - 1);
}

void Host::pump() {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        ImGui_ImplSDL3_ProcessEvent(&e);
        bool inside = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.x >= imgX_ && e.button.y >= imgY_ &&
                      e.button.x < imgX_ + imgW_ && e.button.y < imgY_ + imgH_;
        bool ui = ImGui::GetIO().WantCaptureMouse && !captured_ && !(windowed_ && inside);
        switch (e.type) {
            case SDL_EVENT_QUIT:
                quitting_ = true;
                break;
            case SDL_EVENT_MOUSE_MOTION:
                placeMouse(e.motion.x, e.motion.y);
                if (imgW_ > 0) {
                    dx_ += e.motion.xrel / imgW_ * Screen::W;
                    dy_ += e.motion.yrel / imgH_ * Screen::H;
                }
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                if (ui) break;
                if (e.button.button == SDL_BUTTON_LEFT) now_.left = latched_.left = true;
                if (e.button.button == SDL_BUTTON_RIGHT) now_.right = latched_.right = true;
                if (e.button.button == SDL_BUTTON_MIDDLE) bomb_ = true;
                break;
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (e.button.button == SDL_BUTTON_LEFT) now_.left = false;
                if (e.button.button == SDL_BUTTON_RIGHT) now_.right = false;
                break;
            case SDL_EVENT_KEY_DOWN: {
                if (e.key.repeat || ImGui::GetIO().WantTextInput) break;
                if (e.key.key == SDLK_F11 || (e.key.key == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT))) {
                    SDL_SetWindowFullscreen(win_, !(SDL_GetWindowFlags(win_) & SDL_WINDOW_FULLSCREEN));
                    break;
                }
                if (e.key.mod & (SDL_KMOD_ALT | SDL_KMOD_CTRL | SDL_KMOD_GUI)) break;
                switch (e.key.key) {
                    case SDLK_SPACE:
                        bomb_ = key_ = true;
                        break;
                    case SDLK_P:
                        pauseKey_ = !pauseKey_;
                        break;
                    case SDLK_S:
                        toggleSound();
                        break;
                    case SDLK_M:
                        toggleMusic();
                        break;
                    case SDLK_TAB:
                        if (onTab) onTab();
                        break;
                    case SDLK_LSHIFT:
                    case SDLK_RSHIFT:
                        break;
                    default:
                        key_ = true;
                }
                break;
            }
        }
    }
}

void Host::check() {
    if (quitting_) throw Quit{};
    if (leaving_) {
        leaving_ = false;
        throw Leave{};
    }
}

Mouse Host::held() {
    Mouse m = now_;
    m.left |= latched_.left;
    m.right |= latched_.right;
    latched_ = {};
    if (captured_ && !robot_) {
        m.x = 160 + (int)dx_;
        m.y = 100 + (int)dy_;
        dx_ -= (int)dx_;
        dy_ -= (int)dy_;
    }
    return m;
}

Mouse Host::clicked() {
    Mouse m = now_;
    m.left = latched_.left;
    m.right = latched_.right;
    latched_ = {};
    if (m.any() && clickSounds_) {
        if (!click_) click_ = audio.loadVoc("VOC/CLICK.VOC");
        audio.play(click_, 4);
    }
    return m;
}

void Host::captureMouse(bool on) {
    captured_ = on;
    dx_ = dy_ = 0;
    if (!win_) return;
    SDL_SetWindowRelativeMouseMode(win_, on);
    // The hidden pointer may be anywhere; shots must not press buttons.
    int& flags = ImGui::GetIO().ConfigFlags;
    flags = on ? flags | ImGuiConfigFlags_NoMouse : flags & ~ImGuiConfigFlags_NoMouse;
}

bool Host::takeKey() {
    bool k = key_;
    key_ = false;
    return k;
}

bool Host::takeBomb() {
    bool b = bomb_;
    bomb_ = false;
    return b;
}

void Host::flushInput() {
    key_ = bomb_ = false;
    latched_ = {};
}

void Host::applyVolumes() { audio.setVolumes(soundOff_ ? 0 : soundVolume, musicOff_ ? 0 : musicVolume); }

void Host::setVolumes(int sound, int music) {
    soundVolume = sound;
    musicVolume = music;
    soundOff_ = musicOff_ = false;
    applyVolumes();
}

void Host::toggleSound() {
    soundOff_ = !soundOff_;
    applyVolumes();
}

void Host::toggleMusic() {
    musicOff_ = !musicOff_;
    applyVolumes();
}

// ---- time ----

void Host::waitUntil(double t) {
    if (!win_) {
        clock_ = t;
        return;
    }
    // Keeps drawing the interface at the display's own rate until the frame is due.
    do {
        drawFrame(true);
        clock_ = (double)SDL_GetTicksNS() / 1e6;
        if (pauseKey_) {
            audio.pause(true);
            bool captured = captured_;
            captureMouse(false);  // so that it can reach the menus
            while (pauseKey_ && !quitting_ && !leaving_) drawFrame(true);
            captureMouse(captured);
            audio.pause(false);
            double now = (double)SDL_GetTicksNS() / 1e6;
            paused_ += now - clock_;
            clock_ = t = now;
        }
        if (quitting_ || leaving_) break;
        double left = t - clock_;
        if (left > 0 && left < 4) {
            SDL_DelayNS((Uint64)(left * 1e6));
            clock_ = t;
        }
    } while (clock_ < t);
    clock_ = (double)SDL_GetTicksNS() / 1e6;
}

void Host::show() {
    stepFlash();
    due_ = std::max(due_ + period_, clock_);
    if (robot_) robot_->frame(*this, now_, bomb_, key_);
    if (robot_) latched_ = now_;
    waitUntil(due_);
    check();
}

// Damage turns the palette up four times for two frames; the shield turns it blue.
void Host::stepFlash() {
    int want = hurt_ > 0 ? 1 : shield_ > 0 ? 2 : 0;
    if (want == 0) {
        if (flash_ != 0) scr.dac = saved_;
        flash_ = 0;
        return;
    }
    if (flash_ == 0) saved_ = scr.dac;
    if (want != flash_) {
        for (size_t i = 0; i < saved_.size(); i += 3) {
            if (want == 1) {
                for (size_t c = 0; c < 3; c++) scr.dac[i + c] = (uint8_t)std::min(63, saved_[i + c] * 4);
            } else {
                scr.dac[i] = scr.dac[i + 1] = 0;
                scr.dac[i + 2] = (uint8_t)std::min(63, saved_[i] * 2);
            }
        }
        flash_ = want;
    }
    if (want == 1)
        hurt_--;
    else
        shield_--;
}

void Host::endFlash() {
    hurt_ = shield_ = 0;
    stepFlash();
}

void Host::fadeOut(const Palette& pal) {
    for (int i = 64; i >= 0; i -= 4) {
        for (size_t k = 0; k < pal.size(); k++) scr.dac[k] = (uint8_t)(pal[k] * i >> 6);
        waitUntil(clock_ + 1000.0 / 70);
        check();
    }
}

void Host::fadeIn(const Palette& pal) {
    for (int i = 0; i <= 64; i += 4) {
        for (size_t k = 0; k < pal.size(); k++) scr.dac[k] = (uint8_t)(pal[k] * i >> 6);
        waitUntil(clock_ + 1000.0 / 70);
        check();
    }
}

// ---- drawing ----

void Host::drawFrame(bool game) {
    pump();
    game_ = game;

    if (game) {
        void* pixels;
        int pitch;
        if (SDL_LockTexture(tex_, nullptr, &pixels, &pitch)) {
            uint8_t rgb[256][3];
            for (int i = 0; i < 256; i++)
                for (int c = 0; c < 3; c++) rgb[i][c] = wide(scr.dac[(size_t)i * 3 + c]);
            for (int y = 0; y < Screen::H; y++) {
                uint8_t* to = (uint8_t*)pixels + y * pitch;
                for (int x = 0; x < Screen::W; x++, to += 4) {
                    const uint8_t* c = rgb[scr.px[(size_t)y * Screen::W + x]];
                    to[0] = c[0];
                    to[1] = c[1];
                    to[2] = c[2];
                    to[3] = 255;
                }
            }
            SDL_UnlockTexture(tex_);
        }
    }

    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    bool full = SDL_GetWindowFlags(win_) & SDL_WINDOW_FULLSCREEN;
    float mouseY = ImGui::GetIO().MousePos.y;
    barHeight_ = 0;
    // In full screen the bar comes down when the mouse touches the top edge, and stays while it is on it.
    float reach = barShown_ ? ImGui::GetFrameHeight() : 3;
    barShown_ = false;
    if (!full || (!captured_ && mouseY >= 0 && mouseY < reach) || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup)) {
        if (ImGui::BeginMainMenuBar()) {
            barShown_ = true;
            if (ImGui::BeginMenu("System")) {
                ImGui::MenuItem("Pause", "P", &pauseKey_, game);
                if (ImGui::MenuItem("Full screen", "F11", full)) SDL_SetWindowFullscreen(win_, !full);
                ImGui::MenuItem("Game in window", nullptr, &windowed_);
                ImGui::MenuItem("Square pixels", nullptr, &squarePixels);
                ImGui::MenuItem("Debug window", nullptr, &showDebug);
                ImGui::Separator();
                if (ImGui::MenuItem("Back to the launcher", nullptr, false, game)) leaving_ = true;
                if (ImGui::MenuItem("Quit")) quitting_ = true;
                ImGui::EndMenu();
            }
            if (menus) menus();
            if (game && pauseKey_) ImGui::TextUnformatted("Paused");
            if (!full) barHeight_ = ImGui::GetWindowHeight();
            ImGui::EndMainMenuBar();
        }
    }
    if (panels) panels();

    // The original picture is 320x200 on a 4:3 screen, so its pixels are taller than wide.
    float aspect = squarePixels ? 1.6f : 4.0f / 3.0f;
    int ww = 0, wh = 0;
    SDL_GetWindowSizeInPixels(win_, &ww, &wh);
    float density = SDL_GetWindowPixelDensity(win_);
    if (density <= 0) density = 1;
    auto fit = [&](float x, float y, float w, float h) {
        float iw = w, ih = w / aspect;
        if (ih > h) {
            ih = h;
            iw = h * aspect;
        }
        imgX_ = x + (w - iw) / 2;
        imgY_ = y + (h - ih) / 2;
        imgW_ = iw;
        imgH_ = ih;
    };
    if (windowed_ && game) {
        ImGui::SetNextWindowSize(ImVec2(660, 540), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Game")) {
            ImVec2 pos = ImGui::GetCursorScreenPos(), avail = ImGui::GetContentRegionAvail();
            fit(pos.x, pos.y, avail.x, avail.y);
            ImGui::SetCursorScreenPos(ImVec2(imgX_, imgY_));
            ImGui::Image((ImTextureID)(intptr_t)tex_, ImVec2(imgW_, imgH_));
        }
        ImGui::End();
    } else {
        fit(0, barHeight_, (float)ww / density * (1 - side_), (float)wh / density - barHeight_);
    }

    ImGui::Render();
    SDL_SetRenderDrawColor(ren_, 0, 0, 0, 255);
    SDL_RenderClear(ren_);
    if (game && !windowed_) {
        SDL_FRect r = {imgX_ * density, imgY_ * density, imgW_ * density, imgH_ * density};
        SDL_RenderTexture(ren_, tex_, nullptr, &r);
    }
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), ren_);
    SDL_RenderPresent(ren_);
    bool overGame = game && !ImGui::GetIO().WantCaptureMouse;
    if (overGame)
        SDL_HideCursor();
    else
        SDL_ShowCursor();
}

void Host::setSide(float share) {
    if (share == side_) return;
    bool open = share > side_;
    side_ = share;
    int w = 0, h = 0, x = 0, y = 0;
    if (!win_ || SDL_GetWindowFlags(win_) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED) || open == wide_) return;
    SDL_GetWindowSize(win_, &w, &h);
    wide_ = open;
    if (!open) {
        if (w == wideWidth_) w = narrowWidth_;
        SDL_SetWindowSize(win_, w, h);
        return;
    }
    narrowWidth_ = w;
    w = (int)((float)w / (1 - share) + 0.5f);
    SDL_Rect screen;
    if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(win_), &screen) && SDL_GetWindowPosition(win_, &x, &y)) {
        w = std::min(w, screen.w);
        if (x + w > screen.x + screen.w) SDL_SetWindowPosition(win_, screen.x + screen.w - w, y);
    }
    wideWidth_ = w;
    SDL_SetWindowSize(win_, w, h);
    if (clock_ == 0) SDL_SetWindowPosition(win_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);  // not shown yet
}

void Host::reset() {
    endFlash();
    captureMouse(false);
    pauseKey_ = false;
    flushInput();
    audio.stopSounds();
    audio.stopMusic();
    audio.stopCd();
    audio.pause(false);
}

void Host::drawIdle() {
    drawFrame(false);
    clock_ = due_ = (double)SDL_GetTicksNS() / 1e6;
    leaving_ = false;
    if (quitting_) throw Quit{};
}

bool Host::savePicture(const std::string& path) const {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "P6\n%d %d\n255\n", Screen::W, Screen::H);
    for (uint8_t i : scr.px)
        for (int c = 0; c < 3; c++) std::fputc(wide(scr.dac[(size_t)i * 3 + c]), f);
    bool ok = !std::ferror(f);
    return std::fclose(f) == 0 && ok;
}

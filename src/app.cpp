#include "app.h"

#include <vector>

#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"

bool PlayerShell::init(int initialAudioRate) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        return false;
    }
    const int scale = 3;
    float main_scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (!SDL_CreateWindowAndRenderer("Creature Shock", Fmv::WIDTH * scale, Fmv::HEIGHT * scale,
                                     SDL_WINDOW_RESIZABLE, &win, &ren)) {
        SDL_Log("CreateWindowAndRenderer: %s", SDL_GetError());
        return false;
    }
    SDL_SetRenderLogicalPresentation(ren, Fmv::WIDTH, Fmv::HEIGHT, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                            Fmv::WIDTH, Fmv::HEIGHT);
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);

    SDL_AudioSpec spec = {};
    spec.format = SDL_AUDIO_U8;
    spec.channels = 1;
    spec.freq = initialAudioRate;
    audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (audio) SDL_ResumeAudioStreamDevice(audio);

    // Setup Dear ImGui context.
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); (void)io;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;

    ImGui::StyleColorsDark();

    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(main_scale);
    style.FontScaleDpi = main_scale;

    ImGui_ImplSDL3_InitForSDLRenderer(win, ren);
    ImGui_ImplSDLRenderer3_Init(ren);

    return true;
}

PlayerShell::~PlayerShell() {
    if (ImGui::GetCurrentContext()) {
        ImGui_ImplSDLRenderer3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }
    if (audio) SDL_DestroyAudioStream(audio);
    if (tex) SDL_DestroyTexture(tex);
    if (ren) SDL_DestroyRenderer(ren);
    if (win) SDL_DestroyWindow(win);
    SDL_Quit();
}

bool App::init(int initialAudioRate) {
    running_ = shell_.init(initialAudioRate);
    return running_;
}

void App::quit() {
    input_.quit = true;
    running_ = false;
}

void App::beginFrame() {
    input_ = AppInput{};

    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        ImGui_ImplSDL3_ProcessEvent(&e);
        if (e.type == SDL_EVENT_QUIT) {
            input_.quit = true;
        } else if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) {
            input_.quit = true;
        } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) {
            input_.fired = true;
        } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_MIDDLE) {
            input_.bomb = true;
        }
    }

    float mx = input_.x, my = input_.y;
    Uint32 btn = SDL_GetMouseState(&mx, &my);
    if (shell_.ren) {
        SDL_RenderCoordinatesFromWindow(shell_.ren, mx, my, &input_.x, &input_.y);
    } else {
        input_.x = mx;
        input_.y = my;
    }
    input_.shieldHeld = (btn & SDL_BUTTON_MASK(SDL_BUTTON_RIGHT)) != 0;

    if (input_.quit) running_ = false;
}

void pushFmvAudio(SDL_AudioStream* audio, Fmv& fmv) {
    auto pcm = fmv.takeAudio();
    if (audio && !pcm.empty()) {
        SDL_AudioSpec in = {};
        in.format = SDL_AUDIO_U8;
        in.channels = 1;
        in.freq = fmv.sampleRate();
        SDL_SetAudioStreamFormat(audio, &in, nullptr);
        SDL_PutAudioStreamData(audio, pcm.data(), (int)pcm.size());
    }
}

void tintDamage(uint8_t* rgba) {
    for (int i = 0; i < Fmv::WIDTH * Fmv::HEIGHT; i++) {
        uint8_t* o = rgba + i * 4;
        o[0] = (uint8_t)(128 + o[0] / 2);
        o[1] /= 4;
        o[2] /= 4;
    }
}

void uploadFrame(SDL_Renderer* ren, SDL_Texture* tex, const uint8_t* rgba) {
    SDL_UpdateTexture(tex, nullptr, rgba, Fmv::WIDTH * 4);
    SDL_RenderClear(ren);
    SDL_RenderTexture(ren, tex, nullptr, nullptr);
}

void paceFrame(Uint64& next, double frame_ms) {
    next += (Uint64)(frame_ms + 0.5);
    Uint64 now = SDL_GetTicks();
    if (now < next) SDL_Delay((Uint32)(next - now));
    else next = now;
}

int playStandalone(Fmv& fmv) {
    App app;
    if (!app.init(fmv.sampleRate())) return 1;
    PlayerShell& sh = app.shell();

    std::vector<uint8_t> rgba(Fmv::WIDTH * Fmv::HEIGHT * 4);
    const double frame_ms = 1000.0 / fmv.fps();
    Uint64 next = SDL_GetTicks();
    unsigned long frames = 0;

    app.loop([&](App&) {
        if (!fmv.nextFrame()) return false;
        frames++;

        pushFmvAudio(sh.audio, fmv);

        fmv.toRGBA(rgba.data());
        if (fmv.marker0401() >= 0) {
            tintDamage(rgba.data());
            SDL_Log("  >> 0x0401 marker=%d on frame %lu", fmv.marker0401(), frames);
        }
        uploadFrame(sh.ren, sh.tex, rgba.data());
        SDL_RenderPresent(sh.ren);

        paceFrame(next, frame_ms);
        return true;
    });

    SDL_Log("played %lu frames (%s)", frames, fmv.eof() ? "reached EOF" : "user quit");
    return 0;
}

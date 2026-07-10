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
    if (!SDL_CreateWindowAndRenderer("Creature Shock", Fmv::WIDTH * scale, Fmv::HEIGHT * scale, SDL_WINDOW_RESIZABLE,
                                     &win, &ren)) {
        SDL_Log("CreateWindowAndRenderer: %s", SDL_GetError());
        return false;
    }
    SDL_SetRenderLogicalPresentation(ren, Fmv::WIDTH, Fmv::HEIGHT, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, Fmv::WIDTH, Fmv::HEIGHT);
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
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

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
    m_running = m_shell.init(initialAudioRate);
    return m_running;
}

void App::quit() {
    m_input.quit = true;
    m_running = false;
}

void App::beginFrame() {
    m_input = AppInput{};

    // Open the game render pass: FMV letterbox space + a cleared backbuffer.
    // Logical presentation has to be active before we map the mouse into it
    // below, and endFrame() disables it for the UI pass, so re-assert it here.
    SDL_SetRenderLogicalPresentation(m_shell.ren, Fmv::WIDTH, Fmv::HEIGHT, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_RenderClear(m_shell.ren);

    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        ImGui_ImplSDL3_ProcessEvent(&e);
        if (e.type == SDL_EVENT_QUIT) {
            m_input.quit = true;
        } else if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) {
            m_input.quit = true;
        } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) {
            m_input.fired = true;
        } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_MIDDLE) {
            m_input.bomb = true;
        }
    }

    // Start the Dear ImGui frame
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();

    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("System")) {
            ImGui::MenuItem("Game in window", nullptr, &m_game_windowed);
            ImGui::MenuItem("Debug window", nullptr, &m_show_debug);
            ImGui::MenuItem("ImGui demo", nullptr, &m_show_demo_window);
            ImGui::Separator();
            if (ImGui::MenuItem("Quit")) m_input.quit = true;
            ImGui::EndMenu();
        }
        if (m_menu_hook) m_menu_hook();  // launcher/mode menus (e.g. "Launch")
        ImGui::EndMainMenuBar();
    }

    if (m_show_demo_window) {
        ImGui::ShowDemoWindow(&m_show_demo_window);
    }

    // When ImGui owns the mouse (menu, demo, dragging the game window), don't
    // let the click bleed through into game fire/bomb.
    if (ImGui::GetIO().WantCaptureMouse) {
        m_input.fired = false;
        m_input.bomb = false;
    }

    float mx = m_input.x, my = m_input.y;
    Uint32 btn = SDL_GetMouseState(&mx, &my);
    if (m_game_windowed && m_game_img_size.x > 0.0f) {
        // Windowed: map the window-pixel mouse through the ImGui image rect into
        // the 160x100 game space so aiming/nav still line up with the picture.
        m_input.x = (mx - m_game_img_pos.x) / m_game_img_size.x * Fmv::WIDTH;
        m_input.y = (my - m_game_img_pos.y) / m_game_img_size.y * Fmv::HEIGHT;
    } else if (m_shell.ren) {
        SDL_RenderCoordinatesFromWindow(m_shell.ren, mx, my, &m_input.x, &m_input.y);
    } else {
        m_input.x = mx;
        m_input.y = my;
    }
    m_input.shieldHeld = (btn & SDL_BUTTON_MASK(SDL_BUTTON_RIGHT)) != 0;

    if (m_input.quit) m_running = false;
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

void App::uploadFrame(SDL_Renderer* ren, SDL_Texture* tex, const uint8_t* rgba) {
    SDL_UpdateTexture(tex, nullptr, rgba, Fmv::WIDTH * 4);

    if (!m_game_windowed) {
        // Fullscreen: blit into the letterbox space; ImGui overlays on top. The
        // frame is already cleared by beginFrame(); present happens in endFrame().
        SDL_RenderTexture(ren, tex, nullptr, nullptr);
        m_game_img_size = ImVec2(0, 0);
        return;
    }

    // Windowed: hand the same texture to an ImGui window, aspect-fit and centered.
    // The backbuffer stays cleared behind the UI; the game lives inside ImGui now.
    ImGui::SetNextWindowSize(ImVec2(Fmv::WIDTH * 3 + 16, Fmv::HEIGHT * 3 + 55), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Game")) {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        const float aspect = (float)Fmv::WIDTH / (float)Fmv::HEIGHT;
        float w = avail.x, h = w / aspect;
        if (h > avail.y) {
            h = avail.y;
            w = h * aspect;
        }
        ImVec2 pos = ImGui::GetCursorScreenPos();
        pos.x += (avail.x - w) * 0.5f;
        pos.y += (avail.y - h) * 0.5f;
        ImGui::SetCursorScreenPos(pos);
        ImGui::Image((ImTextureID)(intptr_t)tex, ImVec2(w, h));
        m_game_img_pos = pos;
        m_game_img_size = ImVec2(w, h);
    } else {
        m_game_img_size = ImVec2(0, 0);  // collapsed: fall back to fullscreen mouse mapping
    }
    ImGui::End();
}

void App::endFrame() {
    // UI pass: ImGui renders in real window pixels, so drop the FMV letterbox
    // transform first. The SDL_Renderer backend doesn't account for logical
    // presentation, so leaving it on would scale the UI up and off-screen.
    ImGui::Render();
    SDL_SetRenderLogicalPresentation(m_shell.ren, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), m_shell.ren);
    SDL_RenderPresent(m_shell.ren);
}

void paceFrame(Uint64& next, double frame_ms) {
    next += (Uint64)(frame_ms + 0.5);
    Uint64 now = SDL_GetTicks();
    if (now < next) {
        SDL_Delay((Uint32)(next - now));
    } else {
        next = now;
    }
}

int playStandalone(App& app, Fmv& fmv) {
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
        app.uploadFrame(sh.ren, sh.tex, rgba.data());

        paceFrame(next, frame_ms);
        return true;
    });

    SDL_Log("played %lu frames (%s)", frames, fmv.eof() ? "reached EOF" : "user quit");
    return 0;
}

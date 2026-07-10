#include "app.h"
#include <vector>

bool PlayerShell::init(int initialAudioRate) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        return false;
    }
    const int scale = 3;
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
    return true;
}

PlayerShell::~PlayerShell() {
    if (audio) SDL_DestroyAudioStream(audio);
    if (tex) SDL_DestroyTexture(tex);
    if (ren) SDL_DestroyRenderer(ren);
    if (win) SDL_DestroyWindow(win);
    SDL_Quit();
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

int playStandalone(Fmv& fmv) {
    PlayerShell sh;
    if (!sh.init(fmv.sampleRate())) return 1;

    std::vector<uint8_t> rgba(Fmv::WIDTH * Fmv::HEIGHT * 4);
    const double frame_ms = 1000.0 / fmv.fps();
    Uint64 next = SDL_GetTicks();
    bool running = true;
    unsigned long frames = 0;

    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) running = false;
            else if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) running = false;
        }
        if (!running) break;
        if (!fmv.nextFrame()) break;
        frames++;

        pushFmvAudio(sh.audio, fmv);

        fmv.toRGBA(rgba.data());
        if (fmv.marker0401() >= 0) {
            for (int i = 0; i < Fmv::WIDTH * Fmv::HEIGHT; i++) {
                uint8_t* o = rgba.data() + i * 4;
                o[0] = (uint8_t)(128 + o[0] / 2);
                o[1] /= 4;
                o[2] /= 4;
            }
            SDL_Log("  >> 0x0401 marker=%d on frame %lu", fmv.marker0401(), frames);
        }
        SDL_UpdateTexture(sh.tex, nullptr, rgba.data(), Fmv::WIDTH * 4);
        SDL_RenderClear(sh.ren);
        SDL_RenderTexture(sh.ren, sh.tex, nullptr, nullptr);
        SDL_RenderPresent(sh.ren);

        next += (Uint64)(frame_ms + 0.5);
        Uint64 now = SDL_GetTicks();
        if (now < next) SDL_Delay((Uint32)(next - now));
        else next = now;
    }

    SDL_Log("played %lu frames (%s)", frames, fmv.eof() ? "reached EOF" : "user quit");
    return 0;
}

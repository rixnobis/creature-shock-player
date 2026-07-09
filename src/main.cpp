// Creature Shock FMV player (milestone 1): opens a .AVS/.DAT, plays the video
// with muxed audio in an SDL3 window. Foundation for the QTE engine (asset
// overlays + .B32/.POS sequencer + mouse input layer on top of this).
#include "fmv.h"
#include <SDL3/SDL.h>
#include <cstdio>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 2) {
        SDL_Log("usage: %s <file.avs|file.dat>", argv[0]);
        return 2;
    }

    Fmv fmv;
    if (!fmv.open(argv[1])) {
        SDL_Log("failed to open/parse %s (bad magic or missing file)", argv[1]);
        return 1;
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        return 1;
    }

    const int scale = 3;
    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    if (!SDL_CreateWindowAndRenderer("Creature Shock", Fmv::WIDTH * scale, Fmv::HEIGHT * scale,
                                     SDL_WINDOW_RESIZABLE, &win, &ren)) {
        SDL_Log("CreateWindowAndRenderer: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderLogicalPresentation(ren, Fmv::WIDTH, Fmv::HEIGHT, SDL_LOGICAL_PRESENTATION_LETTERBOX);

    SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                         Fmv::WIDTH, Fmv::HEIGHT);
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);

    // 8-bit unsigned mono PCM ~21739 Hz (SB DSP time-constant 0xD2). Tunable if pitch is off.
    SDL_AudioSpec spec = {};
    spec.format = SDL_AUDIO_U8;
    spec.channels = 1;
    spec.freq = 21739;
    SDL_AudioStream* audio =
        SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (audio) SDL_ResumeAudioStreamDevice(audio);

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

        if (!fmv.nextFrame()) break;   // EOF
        frames++;

        auto pcm = fmv.takeAudio();
        if (audio && !pcm.empty()) SDL_PutAudioStreamData(audio, pcm.data(), (int)pcm.size());

        fmv.toRGBA(rgba.data());
        SDL_UpdateTexture(tex, nullptr, rgba.data(), Fmv::WIDTH * 4);
        SDL_RenderClear(ren);
        SDL_RenderTexture(ren, tex, nullptr, nullptr);
        SDL_RenderPresent(ren);

        next += (Uint64)(frame_ms + 0.5);
        Uint64 now = SDL_GetTicks();
        if (now < next) SDL_Delay((Uint32)(next - now));
        else next = now;   // fell behind; resync clock
    }

    SDL_Log("played %lu frames (%s)", frames, fmv.eof() ? "reached EOF" : "user quit");
    if (audio) SDL_DestroyAudioStream(audio);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}

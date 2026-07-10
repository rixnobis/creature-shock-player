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

void pushFmvAudio(SDL_AudioStream* audio, Fmv& fmv);
int playStandalone(Fmv& fmv);

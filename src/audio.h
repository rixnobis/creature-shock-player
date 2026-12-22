// Sound output: the game's two mixing voices, the sound track of the videos, music and CD audio.
#pragma once
#include <SDL3/SDL.h>

#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "data.h"
#include "music.h"

using Sound = std::shared_ptr<const Bytes>;  // a .VOC file

class Audio {
  public:
    explicit Audio(const GameData& d) : music_(d), data_(d) {}
    ~Audio();
    bool openDevice();

    Sound loadVoc(const std::string& name) const;
    // Priority as in the game: a sound is refused while both voices hold more important ones.
    void play(const Sound& s, int priority, bool loop = false);
    void stopSounds();

    void beginVideo();              // what is already queued of the last video's sound still plays
    void queueVideo(const Bytes& voc);  // the next piece of the VOC stream; empty when a frame has none

    void playMusic(const std::string& name);
    void stopMusic();
    // Falls back to the Sound Blaster and returns false when the device cannot be had.
    bool setMusicDevice(MusicDevice d, const std::string& font = {});
    MusicDevice musicDevice() const { return music_.device(); }
    std::string musicName();
    void playCd(int disc, int track);
    void stopCd();

    void setVolumes(int sound, int music);  // 0-15
    void pause(bool on);

    void render(int16_t* stereo, int n);  // called by the device, or by a test

  private:
    struct Voice {
        Sound hold;
        const uint8_t* data = nullptr;
        uint32_t size = 0;
        double pos = 0, step = 0;
        int priority = 0;
        bool loop = false;
    };
    std::mutex lock_;
    SDL_AudioStream* stream_ = nullptr;
    Voice voices_[2];
    struct Block {
        Bytes samples;
        double step = 0;
    };
    std::deque<Block> video_;  // the first one is playing
    Bytes videoBlock_;         // the VOC block being put together
    double videoPos_ = 0;
    Music music_;
    bool deviceSet_ = false;  // what follows is in use
    MusicDevice deviceAsked_ = MusicDevice::SoundBlaster;
    std::string fontAsked_;
    const GameData& data_;
    std::vector<int16_t> cd_;
    size_t cdPos_ = 0;
    int soundVolume_ = 15;
    bool paused_ = false;

    void finishVideoBlock();
    static void feed(void* self, SDL_AudioStream* s, int need, int total);
};

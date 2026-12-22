// The game's music. Every tune comes twice: a MIDI file (.MID) for General MIDI cards and the Gravis
// UltraSound, and a Creative Music File (.SBP) for the FM chip of a Sound Blaster. Both hold the same kind
// of event stream, and controller 15 marks the point a tune loops back to.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>

#include "data.h"

constexpr int MIX_RATE = 44100;

class MusicSynth {
  public:
    virtual ~MusicSynth() = default;
    virtual void reset() = 0;
    virtual void event(uint8_t status, uint8_t a, uint8_t b) = 0;
    virtual void render(int16_t* stereo, int n) = 0;  // adds n frames
    virtual void setBank(const Bytes&) {}
};

std::unique_ptr<MusicSynth> makeFmSynth();
// Plays the patches in VOC/*.PAT as listed by VOC/DEFAULT.LST. Null when they are not there.
std::unique_ptr<MusicSynth> makePatchSynth(const GameData& d);

// A SoundFont file (.sf2) with the General MIDI instruments. Null when it is not one.
std::unique_ptr<MusicSynth> makeFontSynth(const std::string& path);

enum class MusicDevice { SoundBlaster, UltraSound, SoundFont };

class Music {
  public:
    explicit Music(const GameData& d) : data_(d) {}
    // Loading a synth can take seconds, so that is done apart from the switch. Null when it cannot be had; `font` is
    // the file of a SoundFont.
    static std::unique_ptr<MusicSynth> makeSynth(const GameData& d, MusicDevice dev, const std::string& font = {});
    // Takes the new synth and leaves the old one in `synth`.
    void setDevice(MusicDevice dev, std::unique_ptr<MusicSynth>& synth);
    MusicDevice device() const { return device_; }
    void setVolume(int v) { volume_ = v; }  // 0-15

    // With a tune already playing, the new one waits for the old one to fade out.
    void play(const std::string& name);
    void stop();
    const std::string& playing() const { return name_; }
    void render(int16_t* stereo, int n);

  private:
    const GameData& data_;
    MusicDevice device_ = MusicDevice::SoundBlaster;
    std::unique_ptr<MusicSynth> synth_;
    int volume_ = 15;
    std::string name_, next_;
    Bytes song_;
    size_t pos_ = 0, loop_ = 0;
    uint8_t status_ = 0;
    int division_ = 384;
    double samplesPerTick_ = 0, wait_ = 0;
    double fade_ = 1;
    bool on_ = false;

    void start(std::string name);  // a copy: it may be given next_, which it clears
    uint32_t readLength();
    void runEvent();
};

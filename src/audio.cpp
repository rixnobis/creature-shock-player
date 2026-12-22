#include "audio.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr uint32_t VOC_HEADER = 0x1a;

double rateOf(uint8_t timeConstant) { return 1000000.0 / (256 - timeConstant); }

}  // namespace

Audio::~Audio() {
    if (stream_) SDL_DestroyAudioStream(stream_);
}

bool Audio::openDevice() {
    SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, MIX_RATE};
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, this);
    if (stream_) SDL_ResumeAudioStreamDevice(stream_);
    return stream_ != nullptr;
}

void Audio::feed(void* self, SDL_AudioStream* s, int need, int) {
    std::vector<int16_t> buf((size_t)(need / 4 + 1) * 2, 0);
    ((Audio*)self)->render(buf.data(), (int)buf.size() / 2);
    SDL_PutAudioStreamData(s, buf.data(), (int)(buf.size() * 2));
}

Sound Audio::loadVoc(const std::string& name) const {
    auto b = std::make_shared<Bytes>();
    if (!data_.load(name, *b) || b->size() < VOC_HEADER + 6) return nullptr;
    return b;
}

void Audio::play(const Sound& s, int priority, bool loop) {
    if (!s) return;
    const uint8_t* p = s->data() + VOC_HEADER;
    if (p[0] != 1) return;
    uint32_t len = p[1] | p[2] << 8 | p[3] << 16;
    Voice v;
    v.hold = s;
    v.data = p + 6;
    v.size = std::min<uint32_t>(len < 2 ? 0 : len - 2, (uint32_t)(s->size() - VOC_HEADER - 6));
    v.step = rateOf(p[4]) / MIX_RATE;
    v.priority = priority;
    v.loop = loop;

    std::lock_guard g(lock_);
    // The driver mixes two voices, and a video's sound track takes one of them.
    int usable = video_.empty() ? 2 : 1;
    Voice* pick = nullptr;
    for (int i = 0; i < usable && !pick; i++)
        if (!voices_[i].data) pick = &voices_[i];
    if (!pick) {
        if (loop) return;
        pick = usable == 2 && voices_[0].priority < voices_[1].priority ? &voices_[1] : &voices_[0];
        if (pick->priority * 2 <= priority) return;
    }
    *pick = v;
}

void Audio::stopSounds() {
    std::lock_guard g(lock_);
    for (auto& v : voices_) v = {};
    video_.clear();
    videoBlock_.clear();
    videoPos_ = 0;
}

// The driver holds one block and the one after it; the rest of the last video's sound is dropped.
void Audio::beginVideo() {
    std::lock_guard g(lock_);
    if (video_.size() > 2) video_.resize(2);
    videoBlock_.clear();
}

// The track is a chain of 8192 byte VOC blocks, each {1, u24 length, time constant, codec}, cut up over the
// video's frames. The game plays a block once it is whole, or once a frame brings no more sound.
void Audio::queueVideo(const Bytes& voc) {
    std::lock_guard g(lock_);
    if (voc.empty()) {
        finishVideoBlock();
        return;
    }
    for (uint8_t b : voc) {
        videoBlock_.push_back(b);
        if (videoBlock_.size() == 0x2000) finishVideoBlock();
    }
}

void Audio::finishVideoBlock() {
    if (videoBlock_.size() > 6 && videoBlock_[0] == 1) {
        uint32_t len = videoBlock_[1] | videoBlock_[2] << 8 | videoBlock_[3] << 16;
        size_t end = std::min<size_t>(videoBlock_.size(), 4 + (size_t)len);
        Block b;
        b.step = rateOf(videoBlock_[4]) / MIX_RATE;
        if (end > 6) b.samples.assign(videoBlock_.begin() + 6, videoBlock_.begin() + (long)end);
        if (!b.samples.empty()) video_.push_back(std::move(b));
    }
    videoBlock_.clear();
}

void Audio::playMusic(const std::string& name) {
    std::lock_guard g(lock_);
    music_.play(name);
}

void Audio::stopMusic() {
    std::lock_guard g(lock_);
    music_.stop();
}

bool Audio::setMusicDevice(MusicDevice d, const std::string& font) {
    if (deviceSet_ && d == deviceAsked_ && (d != MusicDevice::SoundFont || font == fontAsked_)) return true;
    deviceAsked_ = d;
    fontAsked_ = font;
    auto synth = Music::makeSynth(data_, d, font);
    bool ok = deviceSet_ = synth != nullptr;
    if (!ok) synth = Music::makeSynth(data_, d = MusicDevice::SoundBlaster);
    std::lock_guard g(lock_);
    music_.setDevice(d, synth);
    return ok;
}

std::string Audio::musicName() {
    std::lock_guard g(lock_);
    return music_.playing();
}

void Audio::playCd(int disc, int track) {
    std::vector<int16_t> pcm;
    data_.loadCdTrack(disc, track, pcm);
    std::lock_guard g(lock_);
    cd_ = std::move(pcm);
    cdPos_ = 0;
}

void Audio::stopCd() {
    std::lock_guard g(lock_);
    cd_.clear();
    cdPos_ = 0;
}

void Audio::setVolumes(int sound, int music) {
    std::lock_guard g(lock_);
    soundVolume_ = sound;
    music_.setVolume(music);
}

void Audio::pause(bool on) {
    std::lock_guard g(lock_);
    paused_ = on;
}

void Audio::render(int16_t* out, int n) {
    std::lock_guard g(lock_);
    if (paused_) return;
    float gain = soundVolume_ == 0 ? 0.0f : (float)std::pow(10.0, (soundVolume_ - 15) * 2 / 20.0) * 160.0f;
    std::vector<float> mix((size_t)n, 0.0f);
    for (auto& v : voices_) {
        for (int i = 0; i < n && v.data; i++) {
            uint32_t k = (uint32_t)v.pos;
            if (k >= v.size) {
                if (!v.loop || v.size == 0) {
                    v = {};
                    break;
                }
                v.pos = std::fmod(v.pos, (double)v.size);
                k = (uint32_t)v.pos;
            }
            float a = v.data[k] - 128.0f, b = k + 1 < v.size ? v.data[k + 1] - 128.0f : a;
            mix[i] += a + (b - a) * (float)(v.pos - k);
            v.pos += v.step;
        }
    }
    for (int i = 0; i < n && !video_.empty(); i++) {
        const Block& now = video_.front();
        size_t k = (size_t)videoPos_;
        float from = now.samples[k] - 128.0f, to = from;
        if (k + 1 < now.samples.size())
            to = now.samples[k + 1] - 128.0f;
        else if (video_.size() > 1)
            to = video_[1].samples[0] - 128.0f;
        mix[(size_t)i] += from + (to - from) * (float)(videoPos_ - (double)k);
        videoPos_ += now.step;
        while (!video_.empty() && videoPos_ >= (double)video_.front().samples.size()) {
            videoPos_ -= (double)video_.front().samples.size();
            video_.pop_front();
        }
        if (video_.empty()) videoPos_ = 0;
    }
    for (int i = 0; i < n; i++)
        out[i * 2] = out[i * 2 + 1] = (int16_t)std::clamp((int)(mix[i] * gain), -32768, 32767);
    for (int i = 0; i < n * 2 && cdPos_ < cd_.size(); i++, cdPos_++)
        out[i] = (int16_t)std::clamp(out[i] + cd_[cdPos_], -32768, 32767);
    music_.render(out, n);
}

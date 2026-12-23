#include "music.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <sstream>
#include <vector>

extern "C" {
#include "opl3.h"
}

namespace {

// ---- FM, as the game's Sound Blaster driver plays it ----

class FmSynth : public MusicSynth {
  public:
    FmSynth() { reset(); }

    void setBank(const Bytes& song) override {
        // CTMF header: +6 offset of the instruments, +8 offset of the events, +36 number of instruments
        bank_.clear();
        if (song.size() < 40) return;
        size_t at = song[6] | song[7] << 8, n = (size_t)(song[36] | song[37] << 8) * 16;
        if (at + n <= song.size()) bank_.assign(song.begin() + at, song.begin() + at + n);
        for (auto& v : voices_) v.program = -1;
    }

    void reset() override {
        OPL3_Reset(&chip_, MIX_RATE);
        write(0x01, 0x20);
        write(0xbd, 0xc0);
        write(0x08, 0x00);
        program_.fill(-1);
        voices_ = {};
        next_ = 0;
        stamp_ = 0;
    }

    void event(uint8_t status, uint8_t a, uint8_t b) override {
        int ch = status & 15;
        switch (status & 0xf0) {
            case 0x90:
                if (b != 0) {
                    noteOn(ch, a, b);
                    break;
                }
                [[fallthrough]];
            case 0x80:
                for (int i = 0; i < 9; i++)
                    if (voices_[i].on && voices_[i].program == program_[ch] && voices_[i].note == a) {
                        release(i);
                        voices_[i].stamp = 0;
                        break;
                    }
                break;
            case 0xc0:
                program_[ch] = a;
                for (int i = 0; i < 9; i++)
                    if (voices_[i].on && voices_[i].channel == ch) release(i);
                break;
            case 0xb0:
                if (a == 0x7b)
                    for (int i = 0; i < 9; i++) {
                        if (voices_[i].on) release(i);
                        voices_[i].program = -1;
                    }
                break;
        }
    }

    void render(int16_t* out, int n) override {
        for (int i = 0; i < n; i++) {
            int16_t s[2];
            OPL3_GenerateResampled(&chip_, s);
            for (int c = 0; c < 2; c++, out++) {
                // Many of the chip's waves are only above zero. A sound card has a capacitor behind it that takes the middle away.
                const float in = (float)(s[c] * 2);
                level_[c] += (in - level_[c]) * 0.001f;
                *out = (int16_t)std::clamp(*out + (int)(in - level_[c]), -32768, 32767);
            }
        }
    }

  private:
    struct Voice {
        bool on = false;
        int program = -1, channel = 0, note = 0;
        uint32_t stamp = 0;
        uint8_t keyReg = 0;
        const uint8_t* ins = nullptr;
    };
    opl3_chip chip_;
    float level_[2] = {};  // the middle of each side
    Bytes bank_;
    std::array<int, 16> program_{};
    std::array<Voice, 9> voices_{};
    int next_ = 0;
    uint32_t stamp_ = 0;

    static constexpr uint8_t MOD[9] = {0, 1, 2, 8, 9, 10, 16, 17, 18};

    void write(int reg, int v) { OPL3_WriteReg(&chip_, (uint16_t)reg, (uint8_t)v); }
    void release(int i) {
        voices_[i].on = false;
        voices_[i].keyReg &= 0xdf;
        write(0xb0 + i, voices_[i].keyReg);
    }

    void noteOn(int ch, int note, int velocity) {
        // Round robin over the free voices, or else the one that started longest ago.
        int pick = -1;
        for (int k = 0; k < 9 && pick < 0; k++)
            if (int i = (next_ + k) % 9; !voices_[i].on) pick = i;
        if (pick < 0) {
            uint32_t best = 0xffffffff;
            for (int k = 0; k < 9; k++)
                if (int i = (next_ + k) % 9; voices_[i].stamp <= best) {
                    best = voices_[i].stamp;
                    pick = i;
                }
            release(pick);
        }
        next_ = (next_ + 1) % 9;
        Voice& v = voices_[pick];
        int count = (int)bank_.size() / 16;
        if (count == 0) return;
        if (v.program != program_[ch] || !v.ins) {
            v.program = program_[ch];
            v.ins = &bank_[(size_t)(((v.program % count) + count) % count) * 16];
            static constexpr uint8_t BASE[5] = {0x20, 0x40, 0x60, 0x80, 0xe0};
            write(0xbd, 0xc0);
            write(0x08, 0x00);
            for (int i = 0; i < 5; i++) {
                write(BASE[i] + MOD[pick], v.ins[i * 2]);
                write(BASE[i] + MOD[pick] + 3, v.ins[i * 2 + 1]);
            }
            write(0xc0 + pick, v.ins[10] | 0x30);
        }
        v.channel = ch;
        v.note = note;
        v.stamp = ++stamp_;
        v.on = true;
        // A level of 63 in the instrument stands for "set it from the velocity".
        int level = ~(velocity >> 1) & 0x3f;
        if ((v.ins[3] & 0x3f) == 0x3f) write(0x43 + MOD[pick], (v.ins[3] & 0xc0) | level);
        if ((v.ins[2] & 0x3f) == 0x3f) write(0x40 + MOD[pick], (v.ins[2] & 0xc0) | level);
        static constexpr uint16_t FREQ[12] = {342, 363, 385, 408, 432, 458, 485, 514, 544, 577, 611, 647};
        int n = (note + v.ins[11]) & 0xff;
        int freq = (((n / 12 - 1) & 7) << 10) | FREQ[n % 12];
        write(0xa0 + pick, freq & 0xff);
        v.keyReg = (uint8_t)(0x20 | freq >> 8);
        write(0xb0 + pick, v.keyReg);
    }
};

// ---- Gravis UltraSound patches ----

struct Patch {
    struct Wave {
        std::vector<float> data;
        double loopStart = 0, loopEnd = 0;
        int rate = 0, low = 0, high = 0, root = 0;
        float pan = 0.5f;
        std::array<double, 6> envRate{}, envLevel{};
        bool loop = false, pingpong = false, sustain = false, envelope = false;
        int scaleNote = 60, scaleFactor = 1024;
        float tremRate = 0, tremDepth = 0, vibRate = 0, vibDepth = 0;
    };
    std::vector<Wave> waves;
};

uint32_t le(const uint8_t* p, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v |= (uint32_t)p[i] << (8 * i);
    return v;
}

bool readPatch(const Bytes& b, Patch& out) {
    if (b.size() < 239 || std::memcmp(b.data(), "GF1PATCH1", 9) != 0) return false;
    int count = b[198];
    size_t o = 239;
    for (int i = 0; i < count && o + 96 <= b.size(); i++) {
        const uint8_t* h = &b[o];
        o += 96;
        uint32_t size = std::min<uint32_t>(le(h + 8, 4), (uint32_t)(b.size() - o));
        Patch::Wave w;
        int modes = h[55];
        bool wide = modes & 1, isUnsigned = modes & 2;
        int unit = wide ? 2 : 1;
        w.loopStart = le(h + 12, 4) / (double)unit + (h[7] & 15) / 16.0;
        w.loopEnd = le(h + 16, 4) / (double)unit + (h[7] >> 4) / 16.0;
        w.rate = (int)le(h + 20, 2);
        w.low = (int)le(h + 22, 4);
        w.high = (int)le(h + 26, 4);
        w.root = (int)le(h + 30, 4);
        w.pan = (h[36] & 15) / 15.0f;
        for (int k = 0; k < 6; k++) {
            // A rate is 6 bits of step and 2 bits of divider; levels run 0-255.
            w.envRate[k] = (double)((h[37 + k] & 63) << (3 * (3 - (h[37 + k] >> 6)))) / 8192.0 * 44100.0 / MIX_RATE;
            w.envLevel[k] = h[43 + k];
        }
        w.tremRate = h[50] / 38.0f * 0.5f;
        w.tremDepth = h[51] / 255.0f;
        w.vibRate = h[53] / 38.0f * 0.5f;
        w.vibDepth = h[54] / 255.0f;
        w.loop = modes & 4;
        w.pingpong = modes & 8;
        w.sustain = modes & 32;
        w.envelope = modes & 64;
        w.scaleNote = (int16_t)le(h + 56, 2);
        w.scaleFactor = (int)le(h + 58, 2);
        if (w.scaleFactor <= 2) w.scaleFactor *= 1024;
        w.data.resize(size / unit);
        for (size_t k = 0; k < w.data.size(); k++) {
            int v = wide ? (int16_t)le(&b[o + k * 2], 2) : (int8_t)b[o + k] * 256;
            if (isUnsigned) v = (int16_t)(v ^ 0x8000);
            w.data[k] = v / 32768.0f;
        }
        o += size;
        if (!w.data.empty() && w.rate > 0 && w.root > 0) out.waves.push_back(std::move(w));
    }
    return !out.waves.empty();
}

class PatchSynth : public MusicSynth {
  public:
    bool load(const GameData& d) {
        Bytes list;
        if (!d.load("VOC/DEFAULT.LST", list)) return false;
        std::istringstream is(std::string(list.begin(), list.end()));
        std::string line;
        while (std::getline(is, line)) {
            std::istringstream ls(line);
            int n = 0, use = 0;
            std::string what;
            if (!(ls >> n >> what) || n < 0 || n > 255) continue;
            if (what == "use" && ls >> use) {
                map_[n] = use;
                continue;
            }
            Bytes b;
            Patch p;
            if (d.load("VOC/" + what, b) && readPatch(b, p)) patches_[n] = std::move(p);
        }
        reset();
        return !patches_.empty();
    }

    void reset() override {
        voices_.clear();
        for (auto& c : channels_) c = {};
    }

    void event(uint8_t status, uint8_t a, uint8_t b) override {
        int ch = status & 15;
        Channel& c = channels_[ch];
        switch (status & 0xf0) {
            case 0x90:
                if (b != 0) {
                    noteOn(ch, a, b);
                    break;
                }
                [[fallthrough]];
            case 0x80:
                for (auto& v : voices_)
                    if (v.channel == ch && v.note == a && !v.released) {
                        if (c.pedal)
                            v.held = true;
                        else
                            v.release();
                    }
                break;
            case 0xb0:
                if (a == 7) c.volume = b / 127.0f;
                if (a == 11) c.expression = b / 127.0f;
                if (a == 10) c.pan = b / 127.0f;
                if (a == 64) {
                    c.pedal = b >= 64;
                    if (!c.pedal)
                        for (auto& v : voices_)
                            if (v.channel == ch && v.held) v.release();
                }
                if (a == 120 || a == 123)
                    for (auto& v : voices_)
                        if (v.channel == ch) v.release();
                break;
            case 0xc0:
                c.program = a;
                break;
            case 0xe0:
                c.bend = ((a | b << 7) - 8192) / 8192.0 * 2.0;
                break;
        }
    }

    void render(int16_t* out, int n) override {
        mix_.assign((size_t)n * 2, 0.0f);
        for (auto& v : voices_) renderVoice(v, n);
        std::erase_if(voices_, [](const Voice& v) { return v.done; });
        for (int i = 0; i < n * 2; i++)
            out[i] = (int16_t)std::clamp(out[i] + (int)(std::tanh(mix_[i] * 0.55f) * 24000.0f), -32768, 32767);
    }

  private:
    struct Channel {
        int program = 0;
        float volume = 100 / 127.0f, expression = 1, pan = 0.5f;
        double bend = 0;
        bool pedal = false;
    };
    struct Voice {
        const Patch::Wave* w;
        int channel, note;
        float gain;
        double pos = 0, step = 0, dir = 1;
        int stage = 0;
        double env = 0;
        bool released = false, held = false, drum = false, done = false;
        double time = 0;
        uint32_t stamp = 0;
        void release() {
            if (released || drum) return;
            released = true;
            if (stage < 3) stage = 3;
        }
    };
    std::map<int, Patch> patches_;
    std::map<int, int> map_;
    std::array<Channel, 16> channels_;
    std::vector<Voice> voices_;
    std::vector<float> mix_;
    uint32_t stamp_ = 0;

    const Patch* find(int n) const {
        for (int hop = 0; hop < 8; hop++) {
            if (auto p = patches_.find(n); p != patches_.end()) return &p->second;
            auto m = map_.find(n);
            if (m == map_.end()) return nullptr;
            n = m->second;
        }
        return nullptr;
    }

    void noteOn(int ch, int note, int velocity) {
        bool drum = ch == 9;
        const Patch* p = find(drum ? 128 + note : 1 + channels_[ch].program);
        if (!p) return;
        double hz = 440000.0 * std::pow(2.0, (note - 69) / 12.0);  // thousandths of a hertz, as in the patches
        const Patch::Wave* w = nullptr;
        double best = 1e18;
        for (auto& x : p->waves) {
            if (hz >= x.low && hz <= x.high) {
                w = &x;
                break;
            }
            if (double d = std::abs(x.root - hz); d < best) {
                best = d;
                w = &x;
            }
        }
        Voice v{w, ch, note, std::pow(velocity / 127.0f, 1.6f)};
        v.drum = drum;
        v.stamp = ++stamp_;
        double semis = (note - w->scaleNote) * (w->scaleFactor / 1024.0);
        double playHz = w->scaleFactor == 1024 ? hz : 440000.0 * std::pow(2.0, (w->scaleNote + semis - 69) / 12.0);
        v.step = w->rate * playHz / w->root / MIX_RATE;
        if (voices_.size() >= 32)  // the card has 32
            voices_.erase(std::min_element(voices_.begin(), voices_.end(),
                                           [](const Voice& a, const Voice& b) { return a.stamp < b.stamp; }));
        voices_.push_back(v);
    }

    void renderVoice(Voice& v, int n) {
        const Channel& c = channels_[v.channel];
        const Patch::Wave& w = *v.w;
        float pan = v.drum ? w.pan : c.pan;
        float g = v.gain * c.volume * c.expression * 1.2f;
        float left = g * std::sqrt(1 - pan), right = g * std::sqrt(pan);
        double step = v.step * std::pow(2.0, c.bend / 12.0);
        for (int i = 0; i < n; i++) {
            if (w.envelope) {
                double to = w.envLevel[v.stage], by = std::max(w.envRate[v.stage], 1e-5);
                if (v.env < to)
                    v.env = std::min(to, v.env + by);
                else
                    v.env = std::max(to, v.env - by);
                if (v.env == to && !(v.stage == 2 && w.sustain && !v.released && !v.drum)) {
                    if (v.stage == 5) {
                        v.done = true;
                        return;
                    }
                    v.stage++;
                }
                if (v.env <= 0 && v.stage > 0) {
                    v.done = true;
                    return;
                }
            } else {
                v.env = v.released ? v.env - 1 : 255;
                if (v.env <= 0) {
                    v.done = true;
                    return;
                }
            }
            size_t k = (size_t)v.pos;
            if (k >= w.data.size()) {
                v.done = true;
                return;
            }
            float f = (float)(v.pos - (double)k);
            float s = w.data[k] + (k + 1 < w.data.size() ? (w.data[k + 1] - w.data[k]) * f : 0);
            // The card's volume is a logarithm: 16 levels to a factor of two.
            s *= (float)std::exp2((v.env - 255) / 16.0);
            double t = v.time / MIX_RATE;
            v.time++;
            if (w.tremDepth > 0) s *= 1 - 0.3f * w.tremDepth * (float)(0.5 + 0.5 * std::sin(6.2832 * w.tremRate * t));
            double vib = w.vibDepth > 0 ? 1 + 0.02 * w.vibDepth * std::sin(6.2832 * w.vibRate * t) : 1;
            mix_[(size_t)i * 2] += s * left;
            mix_[(size_t)i * 2 + 1] += s * right;
            v.pos += step * v.dir * vib;
            if (w.loop && w.loopEnd > w.loopStart) {
                if (v.dir > 0 && v.pos >= w.loopEnd) {
                    if (w.pingpong) {
                        v.dir = -1;
                        v.pos = std::max(w.loopStart, 2 * w.loopEnd - v.pos);
                    } else
                        v.pos -= w.loopEnd - w.loopStart;
                } else if (v.dir < 0 && v.pos <= w.loopStart) {
                    v.dir = 1;
                    v.pos = std::min(w.loopEnd, 2 * w.loopStart - v.pos);
                }
            }
        }
    }
};

}  // namespace

std::unique_ptr<MusicSynth> makeFmSynth() { return std::make_unique<FmSynth>(); }

std::unique_ptr<MusicSynth> makePatchSynth(const GameData& d) {
    auto s = std::make_unique<PatchSynth>();
    if (!s->load(d)) return nullptr;
    return s;
}

// ---- the sequencer ----

void Music::setDevice(MusicDevice dev, std::unique_ptr<MusicSynth>& synth) {
    device_ = dev;
    std::swap(synth_, synth);
    if (on_) start(name_);
}

std::unique_ptr<MusicSynth> Music::makeSynth(const GameData& d, MusicDevice dev, const std::string& font) {
    if (dev == MusicDevice::UltraSound) return makePatchSynth(d);
    if (dev == MusicDevice::SoundFont) return makeFontSynth(font);
    return makeFmSynth();
}

void Music::play(const std::string& name) {
    if (on_)
        next_ = name;
    else
        start(name);
}

void Music::stop() {
    on_ = false;
    name_.clear();
    next_.clear();
    if (synth_) synth_->reset();
}

void Music::start(std::string name) {
    on_ = false;
    fade_ = 1;
    name_ = name;
    next_.clear();
    if (!synth_) {
        device_ = MusicDevice::SoundBlaster;
        synth_ = makeFmSynth();
    }
    synth_->reset();
    if (device_ == MusicDevice::SoundBlaster) {
        if (!data_.load("VOC/" + name + ".SBP", song_) || song_.size() < 40) return;
        synth_->setBank(song_);
        pos_ = song_[8] | song_[9] << 8;
        division_ = song_[10] | song_[11] << 8;
    } else {
        if (!data_.load("VOC/" + name + ".MID", song_) || song_.size() < 22) return;
        pos_ = 22;  // one track, straight after the two headers
        division_ = song_[12] << 8 | song_[13];
    }
    if (division_ <= 0) division_ = 384;
    samplesPerTick_ = 0.5 * MIX_RATE / division_;
    loop_ = 0;
    status_ = 0;
    wait_ = readLength() * samplesPerTick_;
    on_ = true;
}

uint32_t Music::readLength() {
    uint32_t v = 0;
    while (pos_ < song_.size()) {
        uint8_t b = song_[pos_++];
        v = v << 7 | (b & 0x7f);
        if (!(b & 0x80)) break;
    }
    return v;
}

void Music::runEvent() {
    if (pos_ >= song_.size()) {
        on_ = false;
        return;
    }
    if (song_[pos_] & 0x80) status_ = song_[pos_++];
    auto byte = [&] { return pos_ < song_.size() ? song_[pos_++] : (uint8_t)0; };
    if (status_ == 0xff) {
        uint8_t type = byte();
        if (type == 0x2f) {  // end of the tune
            pos_ = loop_;
            if (loop_ == 0) on_ = false;
            return;
        }
        uint32_t n = readLength();
        if (type == 0x51 && n == 3 && pos_ + 3 <= song_.size())
            samplesPerTick_ =
                (song_[pos_] << 16 | song_[pos_ + 1] << 8 | song_[pos_ + 2]) / 1e6 * MIX_RATE / division_;
        pos_ += n;
    } else if (status_ >= 0xf0) {
        pos_ += readLength();
    } else {
        uint8_t a = byte();
        uint8_t b = (status_ & 0xe0) == 0xc0 ? (uint8_t)0 : byte();
        if ((status_ & 0xf0) == 0xb0 && a == 15)
            loop_ = pos_;
        else
            synth_->event(status_, a, b);
    }
}

void Music::render(int16_t* stereo, int n) {
    if (!on_ || !synth_) return;
    std::vector<int16_t> buf((size_t)n * 2, 0);
    int at = 0;
    while (at < n && on_) {
        while (on_ && wait_ < 1) {
            runEvent();
            if (on_) wait_ += readLength() * samplesPerTick_;
        }
        int run = std::min(n - at, std::max(1, (int)wait_));
        synth_->render(&buf[(size_t)at * 2], run);
        at += run;
        wait_ -= run;
    }
    // Volume steps are 2 dB, as in the card's mixer. A tune that has to make way fades out over 16 steps.
    if (!next_.empty()) fade_ -= n / (0.9 * MIX_RATE);
    double v = volume_ + (fade_ - 1) * 15;
    float gain = volume_ == 0 || v <= 0 ? 0.0f : (float)std::pow(10.0, (v - 15) * 2 / 20.0);
    for (int i = 0; i < n * 2; i++) stereo[i] = (int16_t)std::clamp(stereo[i] + (int)(buf[i] * gain), -32768, 32767);
    if (!next_.empty() && fade_ <= 0) start(next_);
}

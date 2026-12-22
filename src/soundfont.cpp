// Music on a SoundFont of the player's own choice, with TinySoundFont, which has no reverb: that is added here.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "music.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
#define TSF_IMPLEMENTATION
#define TSF_STATIC
#include "tsf.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace {

// Schroeder's reverb with Moorer's damping, tuned as Freeverb is: eight combs side by side, then four all-passes.
class Reverb {
  public:
    Reverb() {
        constexpr int COMBS[] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617}, PASSES[] = {556, 441, 341, 225};
        for (size_t side = 0; side < 2; side++) {
            for (size_t i = 0; i < 8; i++) combs_[side][i].line.assign((size_t)COMBS[i] + side * SPREAD, 0.0f);
            for (size_t i = 0; i < 4; i++) passes_[side][i].line.assign((size_t)PASSES[i] + side * SPREAD, 0.0f);
        }
    }
    void clear() {
        for (auto& side : combs_)
            for (Line& l : side) l.clear();
        for (auto& side : passes_)
            for (Line& l : side) l.clear();
    }
    void add(float* stereo, int n) {
        for (int i = 0; i < n; i++, stereo += 2) {
            float in = (stereo[0] + stereo[1]) * SEND, out[2];
            for (size_t side = 0; side < 2; side++) {
                float sum = 0;
                for (Line& l : combs_[side]) {
                    float v = l.line[l.at];
                    l.damped = v * (1 - DAMP) + l.damped * DAMP;
                    l.put(in + l.damped * ROOM + 1e-18f);  // so that silence does not end in denormals
                    sum += v;
                }
                for (Line& l : passes_[side]) {
                    float v = l.line[l.at];
                    l.put(sum + v * 0.5f);
                    sum = v - sum;
                }
                out[side] = sum;
            }
            stereo[0] += out[0];
            stereo[1] += out[1];
        }
    }

  private:
    static constexpr float SEND = 0.004f, ROOM = 0.76f, DAMP = 0.1f;
    static constexpr size_t SPREAD = 23;
    struct Line {
        std::vector<float> line;
        size_t at = 0;
        float damped = 0;
        void put(float v) {
            line[at] = v;
            if (++at == line.size()) at = 0;
        }
        void clear() {
            std::ranges::fill(line, 0.0f);
            damped = 0;
        }
    };
    std::array<std::array<Line, 8>, 2> combs_;
    std::array<std::array<Line, 4>, 2> passes_;
};

// Three copies of the music, each late by a time that swings slowly. What they add to one side they take from the
// other, which is most of the width of the sound.
class Chorus {
  public:
    void clear() { line_.fill(0.0f); }
    void add(float* stereo, int n) {
        for (int i = 0; i < n; i++, stereo += 2) {
            line_[at_] = (stereo[0] + stereo[1]) * SEND;
            float side[2] = {0, 0};
            for (size_t k = 0; k < 3; k++) {
                double late = MIX_RATE * (0.012 + 0.004 * std::sin(phase_ + (double)k * 2.0944));
                size_t whole = (size_t)late;
                float part = (float)(late - (double)whole);
                float a = line_[(at_ - whole) % line_.size()], b = line_[(at_ - whole - 1) % line_.size()];
                side[k & 1] += a + (b - a) * part;
            }
            float swing = side[0] - side[1] * 2;  // two copies on one side, one on the other
            stereo[0] += swing;
            stereo[1] -= swing;
            at_ = (at_ + 1) % line_.size();
            phase_ += 6.283185 * 0.3 / MIX_RATE;
        }
    }

  private:
    static constexpr float SEND = 0.12f;
    std::array<float, 1024> line_{};
    size_t at_ = 0;
    double phase_ = 0;
};

// TinySoundFont trusts the numbers in a file. This looks at all it will use as an index, so that a damaged file is
// refused instead. Returns how many samples the file has, 0 when it is no good.
class FontCheck {
  public:
    explicit FontCheck(const std::string& path) : file_(path, std::ios::binary) {
        file_.seekg(0, std::ios::end);
        size_ = (uint64_t)file_.tellg();
        file_.seekg(0);
        char head[12];
        if (!file_.read(head, 12) || std::memcmp(head, "RIFF", 4) || std::memcmp(head + 8, "sfbk", 4)) return;
        walk(12, size_, true);
        good_ = tables() && samples_ != 0;
    }
    uint32_t samples() const { return good_ ? samples_ : 0; }

  private:
    std::ifstream file_;
    uint64_t size_ = 0;
    uint32_t samples_ = 0;
    std::map<std::string, std::vector<uint8_t>> tables_;
    bool good_ = false, broken_ = false;

    void walk(uint64_t at, uint64_t end, bool top) {
        while (at + 8 <= end && !broken_) {
            char head[12] = {};
            file_.clear();
            file_.seekg((std::streamoff)at);
            file_.read(head, top ? 12 : 8);
            uint32_t n = 0;
            for (int i = 3; i >= 0; i--) n = n << 8 | (uint8_t)head[4 + i];
            std::string id(head, 4);
            at += 8;
            if (n > end - at) {
                broken_ = true;
            } else if (top) {
                if (id == "LIST" && n >= 4 && std::memcmp(head + 8, "INFO", 4)) walk(at + 4, at + n, false);
            } else if (id == "smpl") {
                samples_ = n / 2;
            } else {
                auto& t = tables_[id];
                t.resize(n);
                broken_ = !file_.read((char*)t.data(), n);
            }
            at += n + (n & 1);
        }
    }
    size_t count(const char* id, size_t record) {
        auto& t = tables_[id];
        return t.empty() || t.size() % record ? 0 : t.size() / record;
    }
    static uint32_t word(const std::vector<uint8_t>& t, size_t at) { return (uint32_t)(t[at] | t[at + 1] << 8); }
    // The records of one table say where theirs begin in the next.
    bool indices(const char* from, size_t record, size_t field, const char* to, size_t toRecord) {
        size_t n = count(from, record), limit = count(to, toRecord);
        uint32_t last = 0;
        for (size_t i = 0; i < n; i++) {
            uint32_t v = word(tables_[from], i * record + field);
            if (v < last || v >= limit) return false;
            last = v;
        }
        return n != 0;
    }
    bool tables() {
        if (broken_ || !count("pmod", 10) || !count("imod", 10) || !count("pgen", 4)) return false;
        if (!indices("phdr", 38, 24, "pbag", 4) || !indices("pbag", 4, 0, "pgen", 4)) return false;
        if (!indices("inst", 22, 20, "ibag", 4) || !indices("ibag", 4, 0, "igen", 4)) return false;
        size_t instruments = count("inst", 22), samples = count("shdr", 46);
        auto &pgen = tables_["pgen"], &igen = tables_["igen"], &shdr = tables_["shdr"];
        for (size_t i = 0; i < pgen.size(); i += 4)  // 41: instrument. The last one only ends the table.
            if (word(pgen, i) == 41 && word(pgen, i + 2) + 1 >= instruments) return false;
        for (size_t i = 0; i < igen.size(); i += 4)  // 53: sample
            if (word(igen, i) == 53 && word(igen, i + 2) >= samples) return false;
        for (size_t i = 0; i < samples; i++)
            if (word(shdr, i * 46 + 44) & 0x10) return false;  // packed with Ogg Vorbis: an .sf3
        return true;
    }
};

class FontSynth : public MusicSynth {
  public:
    FontSynth(tsf* font, uint32_t samples) : font_(font) {
        for (int i = 0; i < font_->presetNum; i++) {
            drums_ |= font_->presets[i].bank == 128;
            for (int k = 0; k < font_->presets[i].regionNum; k++) {
                tsf_region& r = font_->presets[i].regions[k];
                r.end = std::min(r.end, samples - 1);  // it reads one ahead
                r.offset = std::min(r.offset, r.end);
            }
        }
        tsf_set_output(font_, TSF_STEREO_INTERLEAVED, MIX_RATE, -6);
        tsf_set_max_voices(font_, 128);
        // TinySoundFont takes a tenth of what the file says. Players that fonts are made for take 0.4 of it.
        for (int i = 0; i < font_->presetNum; i++)
            for (int k = 0; k < font_->presets[i].regionNum; k++) font_->presets[i].regions[k].attenuation *= 4;
        reset();
    }
    ~FontSynth() override { tsf_close(font_); }
    FontSynth(const FontSynth&) = delete;
    FontSynth& operator=(const FontSynth&) = delete;

    void reset() override {
        tsf_reset(font_);
        program_.fill(0);
        for (int c = 0; c < 16; c++) {
            tsf_channel_set_presetnumber(font_, c, 0, c == 9);
            volume_[(size_t)c] = {100, 127};
            setVolume(c);
        }
        chorus_.clear();
        reverb_.clear();
    }

    void event(uint8_t status, uint8_t a, uint8_t b) override {
        int c = status & 15;
        switch (status & 0xf0) {
            case 0x80:
                tsf_channel_note_off(font_, c, a);
                break;
            case 0x90:
                if (b == 0)
                    tsf_channel_note_off(font_, c, a);
                else if (c != 9 || drums_)
                    noteOn(c, a, b);
                break;
            case 0xb0:
                if (a == 7 || a == 11) {
                    volume_[(size_t)c][a == 11] = b;
                    setVolume(c);
                } else if (a == 121) {
                    tsf_channel_midi_control(font_, c, a, b);
                    tsf_channel_set_presetnumber(font_, c, program_[(size_t)c], c == 9);
                    volume_[(size_t)c][1] = 127;
                    setVolume(c);
                } else if (a != 0 && a != 32 && a != 39 && a != 43) {  // General MIDI has no banks
                    tsf_channel_midi_control(font_, c, a, b);
                }
                break;
            case 0xc0:
                program_[(size_t)c] = a;
                tsf_channel_set_presetnumber(font_, c, a, c == 9);
                break;
            case 0xe0:
                tsf_channel_set_pitchwheel(font_, c, a | b << 7);
                break;
        }
    }

    void render(int16_t* out, int n) override {
        mix_.assign((size_t)n * 2, 0.0f);
        tsf_render_float(font_, mix_.data(), n, 0);
        chorus_.add(mix_.data(), n);
        reverb_.add(mix_.data(), n);
        for (int i = 0; i < n * 2; i++) {
            float v = mix_[(size_t)i], loud = std::abs(v);
            if (loud > KNEE) v = std::copysign(KNEE + (1 - KNEE) * std::tanh((loud - KNEE) / (1 - KNEE)), v);
            out[i] = (int16_t)std::clamp(out[i] + (int)(v * 32767), -32768, 32767);
        }
    }

  private:
    static constexpr float KNEE = 0.8f;  // above this, peaks are rounded off
    tsf* font_;
    bool drums_ = false;
    std::array<uint8_t, 16> program_{};
    std::array<std::array<uint8_t, 2>, 16> volume_{};  // controllers 7 and 11

    // The curve of the SoundFont standard for loudness, by controller or by key.
    static float square(uint8_t v) { return (float)(v * v) / (127 * 127); }
    // The library picks the instrument's layer by velocity, and is too gentle with it as loudness: the other half of the
    // square is added to the voices it has just started.
    void noteOn(int c, uint8_t key, uint8_t velocity) {
        float v = (float)velocity / 127;
        unsigned int mark = font_->voicePlayIndex;
        tsf_channel_note_on(font_, c, key, v);
        for (int i = 0; i < font_->voiceNum; i++) {
            tsf_voice& voice = font_->voices[i];
            if (voice.playingPreset != -1 && voice.playIndex == mark) voice.noteGainDB += tsf_gainToDecibels(v);
        }
    }
    void setVolume(int c) {
        tsf_channel_set_volume(font_, c, square(volume_[(size_t)c][0]) * square(volume_[(size_t)c][1]));
    }
    Chorus chorus_;
    Reverb reverb_;
    std::vector<float> mix_;
};

}  // namespace

std::unique_ptr<MusicSynth> makeFontSynth(const std::string& path) {
    uint32_t samples = path.empty() ? 0 : FontCheck(path).samples();
    tsf* font = samples < 2 ? nullptr : tsf_load_filename(path.c_str());
    if (!font || tsf_get_presetcount(font) == 0) {
        if (font) tsf_close(font);
        return nullptr;
    }
    return std::make_unique<FontSynth>(font, samples);
}

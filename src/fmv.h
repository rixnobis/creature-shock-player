// Creature Shock video (.DAT and .AVS files are the same format).
//
//   header: magic 0x5777, u16 length of the rest (16), w, h, bpp, fps, block count, 0, then {more, size}
//   stream: blocks of records, each block ending in {u16 more, u16 size of the next block}
//   record: {u16 tag, u16 size with this header}, payload
//     0x100 whole picture, 0x101-0x103 changes (vector quantised 3x3, 2x2 and 2x3 tiles)
//     0x200 sound (VOC blocks cut into pieces), 0x300 palette
//     0x400 where the targets are on this frame, 0x401 the player gets hurt on this frame
//
// The picture is 318x198 and sits at x 0, y 1 on the 320x200 screen. Segments alternate between palette
// entries 0-127 and 128-255, so that one can replace the other without a flash; `half` is 0 or 0x80.
#pragma once
#include <array>
#include <memory>

#include "data.h"
#include "image.h"

class Fmv {
  public:
    static constexpr int W = 318, H = 198, TOP = 1;

    struct Target {  // a 1 bit per pixel mask, lowest bit leftmost
        int x = 0, y = 0, w = 0, h = 0;
        const uint8_t* bits = nullptr;
        bool hit(int px, int py) const {
            if (!bits || px < x || py < y || px >= x + w || py >= y + h) return false;
            int i = (py - y) * w + (px - x);
            return bits[i >> 3] >> ((px - x) & 7) & 1;
        }
    };

    bool open(std::shared_ptr<DataFile> file, uint32_t offset, uint8_t half);
    // Decodes one block into the screen and its palette. False at the end of the stream.
    bool step(Screen& scr);

    int frames() const { return frames_; }
    const std::array<Target, 4>& targets() const { return targets_; }
    int damage() const { return damage_; }
    const Bytes& sound() const { return sound_; }  // what this block added to the VOC stream

  private:
    std::shared_ptr<DataFile> file_;
    uint32_t pos_ = 0;
    bool more_ = false;
    int size_ = 0, frames_ = 0, damage_ = 0;
    uint8_t half_ = 0;
    Bytes block_, sound_;
    std::array<Target, 4> targets_;
};

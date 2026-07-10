// Creature Shock FMV (.DAT/.AVS) streaming decoder.
// Ports the byte-verified codec from fmvdump.c into a streaming class: opens a
// container, steps it block-by-block, decodes VQ video onto a persistent 8bpp
// framebuffer, tracks the palette, and accumulates the muxed PCM audio.
//
// Format (all little-endian), proven against real disc files:
//   20-byte header: magic 0x5777, w, h, bpp, fps, block_count, ...
//   stream = chain of blocks; each block = records + [u16 has_next][u16 next_size]
//   record = [u16 tag][u16 size incl. header][payload]
//   tags: 0x100 intra VQ, 0x101/2/3 delta VQ, 0x200 PCM, 0x300 palette,
//         0x400/0x401 overlay cels (ignored here)
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

class Fmv {
  public:
    static constexpr int FB_STRIDE = 320;  // framebuffer pitch in pixels
    static constexpr int WIDTH = 318;      // active image
    static constexpr int HEIGHT = 198;

    ~Fmv() { close(); }

    bool open(const std::string& path);
    void close();

    // Reposition an already-open file to a segment whose 0x5777 header starts at
    // `offset` bytes in (LEVELn.DAT is a concatenation of independent FMV segments,
    // located via the .POS table). Resets decode state; play with nextFrame().
    bool seekSegment(uint32_t offset);

    // Advance until the next video frame is presented. Returns false at EOF.
    bool nextFrame();

    // Convert the current 8bpp framebuffer through the palette into WIDTH*HEIGHT
    // RGBA (bytes R,G,B,A) at `out` (must hold WIDTH*HEIGHT*4 bytes).
    void toRGBA(uint8_t* out) const;

    // Move out PCM (8-bit unsigned mono) decoded since the last call.
    std::vector<uint8_t> takeAudio() {
        auto a = std::move(audio_);
        audio_.clear();
        return a;
    }

    int fps() const { return fps_; }
    bool eof() const { return eof_; }

    // Sample rate from the VOC time constant (rate = 1000000/(256-TC)). The 0x200
    // byte stream is a sequence of VOC Sound-Data blocks (01 [len24] [TC] [codec] +
    // samples, tiling every 4+len24 = 8192 bytes), NOT bare PCM - measured against
    // SHOCK.LE's sound driver (FUN_0004becc parses exactly this header) and 3GL.AVS
    // bytes (TC=0xD3 -> 22222 Hz, codec 0 = 8-bit unsigned).
    int sampleRate() const { return sampleRate_; }

    // Total block/frame count from the segment header (+12); the game's be484
    // (drives the "zones display in the last 25 frames" rule).
    int totalFrames() const { return totalFrames_; }

    // Diagnostic: the 0x0401 marker value present on the current frame, or -1 if
    // none. 0x0401 is a fight-only record (see SHOCK.LE); this exposes it so the
    // renderer can flag those frames so they can be matched by eye.
    int marker0401() const { return marker0401_; }

    // Per-frame shootable-target from the 0x0400 record: a 1bpp silhouette mask
    // (w pixels wide, w/8 bytes per row, h rows, MSB-first) at screen position (x,y).
    // valid=false when the current frame carries no 0x0400. The target's hitbox.
    struct Target {
        bool valid = false;
        int x = 0, y = 0, w = 0, h = 0;
        std::vector<uint8_t> mask;
    };
    const Target& target() const { return target_; }

  private:
    bool readHeaderHere();  // read+validate a 20-byte segment header at the current file position
    bool readBlock();       // read+process one block; returns true if it produced a video frame
    void feedAudio(const uint8_t* p, uint32_t n);  // VOC-block parser over the 0x200 byte stream
    void decodeIntra(const uint8_t* pl, uint32_t sz);
    void decodeDelta(const uint8_t* pl, uint32_t sz, int tw, int th, int cols, int rows, uint32_t ctrlOff,
                     uint32_t idxOff);

    FILE* f_ = nullptr;
    uint8_t fb_[FB_STRIDE * 200] = {};
    uint8_t pal_[256][3] = {};
    std::vector<uint8_t> audio_;
    std::vector<uint8_t> block_;
    uint32_t blockSize_ = 0;
    bool hasNext_ = false;
    bool started_ = false;
    bool eof_ = false;
    int fps_ = 15;
    int totalFrames_ = 0;
    int sampleRate_ = 22222;    // updated from each VOC block's TC
    uint32_t vocHdrNeed_ = 6;   // header bytes still to accumulate (may split across records)
    uint32_t vocDataLeft_ = 0;  // sample bytes left in the current VOC block
    bool vocStop_ = false;      // hit a VOC terminator / non-01 block
    std::vector<uint8_t> vocHdrBuf_;
    int marker0401_ = -1;  // 0x0401 value on the frame nextFrame() just produced (-1 = none)
    Target target_;        // 0x0400 shootable target on the frame nextFrame() just produced
};

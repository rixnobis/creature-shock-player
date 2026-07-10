// Creature Shock 2D assets: .PAL palettes and .SPR sprites (byte-verified formats).
//   .PAL = 768 bytes = 256 RGB triplets, 6-bit VGA (0..63); scale <<2 for 8-bit.
//   .SPR = u16 w, h, anchor_x, anchor_y, then w*h 8bpp indices (index 0 = transparent).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Palette {
    uint8_t rgb[256][3] = {};
    bool load(const std::string& path);
};

class Sprite {
  public:
    bool load(const std::string& path);
    int w() const { return w_; }
    int h() const { return h_; }
    int anchorX() const { return ax_; }
    int anchorY() const { return ay_; }
    bool ok() const { return !px_.empty(); }

    // Blit into an RGBA buffer (dstW x dstH) with the sprite's anchor placed at (x,y);
    // index 0 is transparent. Colors come from `pal`.
    void blit(uint8_t* dst, int dstW, int dstH, int x, int y, const Palette& pal) const;

    // Adopt a decoded pixel buffer (used by the .ANL loader).
    void adopt(int w, int h, int ax, int ay, std::vector<uint8_t> px) {
        w_ = w;
        h_ = h;
        ax_ = ax;
        ay_ = ay;
        px_ = std::move(px);
    }

  private:
    int w_ = 0, h_ = 0, ax_ = 0, ay_ = 0;
    std::vector<uint8_t> px_;
};

// Decode a .ANL animation (leading u16 skipped; per-frame [w][h][x][y] + RLE:
// byte!=0 = literal pixel, 00 NN = NN transparent) into `count` sprites. Frame
// offsets become negated anchors. Byte-verified vs SHOCK.LE FUN_000168be;
// ARROW2.ANL = 46 frames (the in-game mouse cursor).
bool loadAnl(const std::string& path, std::vector<Sprite>& out, int count);

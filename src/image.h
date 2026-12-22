// The 320x200 screen, its palette, and the game's picture formats.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "data.h"

using Palette = std::array<uint8_t, 768>;  // 256 RGB triplets, 6 bits each as on the VGA

struct Image {
    int w = 0, h = 0;
    int ax = 0, ay = 0;  // subtracted from the draw position
    std::vector<uint8_t> px;
    bool ok() const { return !px.empty(); }
    uint8_t at(int x, int y) const { return px[(size_t)y * w + x]; }
};

struct Screen {
    static constexpr int W = 320, H = 200;
    std::array<uint8_t, W * H> px{};
    Palette dac{};

    void clear() { px.fill(0); }
    void draw(const Image& img, int x, int y);                 // colour 0 is transparent
    void drawScaled(const Image& img, int x, int y, float scale);  // x, y is where the anchor goes
    void drawBackdrop(const Image& img, int sx, int sy);       // opaque, a 320x200 window of img
};

bool loadPalette(const GameData& d, const std::string& name, Palette& pal);
// Counted palette (u16 colours, then the triplets) written into `pal` from entry `first`.
bool loadPaletteAt(const GameData& d, const std::string& name, Palette& pal, int first);

// The entries from `first` on of a whole palette file.
bool loadPaletteTail(const GameData& d, const std::string& name, Palette& pal, int first);

bool loadSpr(const GameData& d, const std::string& name, Image& out);                 // .SPR, raw
bool loadSpc(const GameData& d, const std::string& name, Image& out, int colourBase);  // .SPC, packed
bool loadAni(const GameData& d, const std::string& name, std::vector<Image>& out, int colourBase);  // .ANI
bool loadBck(const GameData& d, const std::string& name, Image& out, int colourBase);  // .BCK, packed backdrop
bool loadLbm(const GameData& d, const std::string& name, Image& out, Palette& pal);    // .LBM, IFF PBM

// .ANL: u16 count, then frames of {w, h, ax, ay} and zero-run packed pixels.
class AnlReader {
  public:
    bool load(const GameData& d, const std::string& name);
    int count() const { return count_; }
    void rewind() { pos_ = 2; }
    bool next(Image& out);

  private:
    Bytes data_;
    size_t pos_ = 0;
    int count_ = 0;
};
bool loadAnl(const GameData& d, const std::string& name, std::vector<Image>& out, int count);

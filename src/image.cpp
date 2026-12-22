#include "image.h"

#include <algorithm>
#include <cstring>

namespace {

int rd16(const Bytes& d, size_t o) { return o + 2 <= d.size() ? (int16_t)(d[o] | d[o + 1] << 8) : 0; }

uint32_t be32(const Bytes& d, size_t o) {
    return o + 4 <= d.size() ? (uint32_t)d[o] << 24 | d[o + 1] << 16 | d[o + 2] << 8 | d[o + 3] : 0;
}

bool header(const Bytes& d, size_t o, Image& out) {
    out.w = rd16(d, o);
    out.h = rd16(d, o + 2);
    out.ax = rd16(d, o + 4);
    out.ay = rd16(d, o + 6);
    return o + 8 <= d.size() && out.w > 0 && out.h > 0;
}

// Runs of a byte: high bit set = count, then the value. `keepZero` leaves colour 0 alone when rebasing.
bool unpack(const Bytes& d, size_t& o, std::vector<uint8_t>& px, size_t n, int base, bool keepZero) {
    px.resize(n);
    size_t i = 0;
    while (i < n) {
        if (o >= d.size()) return false;
        int run = 1;
        uint8_t v = d[o++];
        if (v & 0x80) {
            run = v & 0x7f;
            if (o >= d.size()) return false;
            v = d[o++];
        }
        if (v != 0 || !keepZero) v = (uint8_t)(v + base);
        for (; run > 0 && i < n; run--) px[i++] = v;
    }
    return true;
}

}  // namespace

void Screen::draw(const Image& img, int x, int y) {
    x -= img.ax;
    y -= img.ay;
    int x0 = std::max(0, -x), x1 = std::min(img.w, W - x);
    for (int sy = std::max(0, -y); sy < img.h && y + sy < H; sy++)
        for (int sx = x0; sx < x1; sx++)
            if (uint8_t c = img.at(sx, sy)) px[(size_t)(y + sy) * W + x + sx] = c;
}

// The game steps through the picture in 1/256ths, for shrinking and for stretching alike.
void Screen::drawScaled(const Image& img, int x, int y, float scale) {
    int s = (int)(scale * 256.0f);
    if (s <= 0 || !img.ok()) return;
    if (s == 256) return draw(img, x, y);
    x -= (int)(img.ax * scale);
    y -= (int)(img.ay * scale);
    int w = img.w * s >> 8, h = img.h * s >> 8;
    int step = 0x10000 / s;
    for (int dy = std::max(0, -y); dy < h && y + dy < H; dy++) {
        int sy = std::min((dy * step + step / 2) >> 8, img.h - 1);
        for (int dx = std::max(0, -x); dx < w && x + dx < W; dx++) {
            int sx = std::min((dx * step + step / 2) >> 8, img.w - 1);
            if (uint8_t c = img.at(sx, sy)) px[(size_t)(y + dy) * W + x + dx] = c;
        }
    }
}

void Screen::drawBackdrop(const Image& img, int sx, int sy) {
    for (int y = 0; y < H; y++) {
        uint8_t* to = &px[(size_t)y * W];
        if (y + sy < 0 || y + sy >= img.h || sx < 0 || sx + W > img.w)
            std::memset(to, 0, W);
        else
            std::memcpy(to, &img.px[(size_t)(y + sy) * img.w + sx], W);
    }
}

bool loadPalette(const GameData& d, const std::string& name, Palette& pal) {
    Bytes b;
    if (!d.load(name, b) || b.size() < pal.size()) return false;
    std::copy_n(b.begin(), pal.size(), pal.begin());
    return true;
}

bool loadPaletteAt(const GameData& d, const std::string& name, Palette& pal, int first) {
    Bytes b;
    if (!d.load(name, b)) return false;
    size_t n = (size_t)rd16(b, 0) * 3;
    if (b.size() < 2 + n || first * 3 + n > pal.size()) return false;
    std::copy_n(b.begin() + 2, n, pal.begin() + first * 3);
    return true;
}

bool loadPaletteTail(const GameData& d, const std::string& name, Palette& pal, int first) {
    Palette whole;
    if (!loadPalette(d, name, whole)) return false;
    std::copy(whole.begin() + first * 3, whole.end(), pal.begin() + first * 3);
    return true;
}

bool loadSpr(const GameData& d, const std::string& name, Image& out) {
    Bytes b;
    if (!d.load(name, b) || !header(b, 0, out)) return false;
    size_t n = (size_t)out.w * out.h;
    if (b.size() < 8 + n) return false;
    out.px.assign(b.begin() + 8, b.begin() + 8 + n);
    return true;
}

bool loadSpc(const GameData& d, const std::string& name, Image& out, int base) {
    Bytes b;
    size_t o = 8;
    return d.load(name, b) && header(b, 0, out) && unpack(b, o, out.px, (size_t)out.w * out.h, base, true);
}

bool loadAni(const GameData& d, const std::string& name, std::vector<Image>& out, int base) {
    Bytes b;
    if (!d.load(name, b) || b.size() < 2) return false;
    size_t o = 2;
    out.assign((size_t)std::max(0, rd16(b, 0)), Image());
    for (auto& f : out) {
        if (!header(b, o, f)) return false;
        o += 8;
        if (!unpack(b, o, f.px, (size_t)f.w * f.h, base, true)) return false;
    }
    return !out.empty();
}

bool loadBck(const GameData& d, const std::string& name, Image& out, int base) {
    Bytes b;
    if (!d.load(name, b) || b.size() < 4) return false;
    out.w = rd16(b, 0);
    out.h = rd16(b, 2);
    size_t o = 4;
    return out.w > 0 && out.h > 0 && unpack(b, o, out.px, (size_t)out.w * out.h, base, false);
}

bool loadLbm(const GameData& d, const std::string& name, Image& out, Palette& pal) {
    Bytes b;
    if (!d.load(name, b) || be32(b, 0) != 0x464f524d || be32(b, 8) != 0x50424d20) return false;  // FORM PBM
    bool packed = false;
    for (size_t o = 12; o + 8 <= b.size();) {
        uint32_t id = be32(b, o), n = be32(b, o + 4);
        o += 8;
        if (n > b.size() - o) n = (uint32_t)(b.size() - o);
        if (id == 0x424d4844) {  // BMHD
            if (n < 11) return false;
            out.w = b[o] << 8 | b[o + 1];
            out.h = b[o + 2] << 8 | b[o + 3];
            packed = b[o + 10] == 1;
        } else if (id == 0x434d4150) {  // CMAP
            for (uint32_t i = 0; i < n && i < pal.size(); i++) pal[i] = b[o + i] >> 2;
        } else if (id == 0x424f4459) {  // BODY
            int stride = (out.w + 1) & ~1;
            if (stride <= 0 || out.h <= 0) return false;
            out.w = stride;
            out.px.assign((size_t)stride * out.h, 0);
            size_t end = o + n, i = 0;
            while (o < end && i < out.px.size()) {
                if (!packed) {
                    out.px[i++] = b[o++];
                    continue;
                }
                int c = (int8_t)b[o++];
                if (c >= 0) {
                    for (c++; c > 0 && o < end && i < out.px.size(); c--) out.px[i++] = b[o++];
                } else if (o < end) {
                    uint8_t v = b[o++];
                    for (c = 1 - c; c > 0 && i < out.px.size(); c--) out.px[i++] = v;
                }
            }
            return i == out.px.size();
        }
        o += (n + 1) & ~1u;
    }
    return false;
}

bool AnlReader::load(const GameData& d, const std::string& name) {
    if (!d.load(name, data_) || data_.size() < 2) return false;
    count_ = rd16(data_, 0);
    rewind();
    return true;
}

bool AnlReader::next(Image& out) {
    if (!header(data_, pos_, out)) return false;
    pos_ += 8;
    size_t n = (size_t)out.w * out.h, i = 0;
    out.px.assign(n, 0);
    while (i < n) {
        if (pos_ >= data_.size()) return false;
        if (uint8_t v = data_[pos_++])
            out.px[i++] = v;
        else if (pos_ < data_.size())
            i += data_[pos_++];
    }
    return true;
}

bool loadAnl(const GameData& d, const std::string& name, std::vector<Image>& out, int count) {
    AnlReader r;
    if (!r.load(d, name)) return false;
    out.assign((size_t)count, Image());
    for (auto& f : out)
        if (!r.next(f)) return false;
    return true;
}

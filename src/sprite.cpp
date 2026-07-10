#include "sprite.h"

#include <cstdio>

static bool slurp(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n < 0) {
        std::fclose(f);
        return false;
    }
    out.resize((size_t)n);
    size_t got = std::fread(out.data(), 1, (size_t)n, f);
    std::fclose(f);
    return got == (size_t)n;
}

bool Palette::load(const std::string& path) {
    std::vector<uint8_t> d;
    if (!slurp(path, d) || d.size() < 768) return false;
    for (int i = 0; i < 256; i++) {
        rgb[i][0] = (uint8_t)(d[i * 3 + 0] << 2);  // 6-bit VGA -> 8-bit
        rgb[i][1] = (uint8_t)(d[i * 3 + 1] << 2);
        rgb[i][2] = (uint8_t)(d[i * 3 + 2] << 2);
    }
    return true;
}

bool Sprite::load(const std::string& path) {
    std::vector<uint8_t> d;
    if (!slurp(path, d) || d.size() < 8) return false;
    auto rd16 = [&](int o) { return (int)(d[o] | (d[o + 1] << 8)); };
    w_ = rd16(0);
    h_ = rd16(2);
    ax_ = rd16(4);
    ay_ = rd16(6);
    if (w_ <= 0 || h_ <= 0 || (size_t)(8 + w_ * h_) > d.size()) return false;
    px_.assign(d.begin() + 8, d.begin() + 8 + (size_t)w_ * h_);
    return true;
}

// .ANL frame animation (format byte-verified vs SHOCK.LE FUN_000168be): leading u16
// skipped, then per frame [u16 w][u16 h][u16 x][u16 y] + RLE (byte!=0 = one literal
// pixel; 00 NN = NN transparent pixels). Frame x/y = placement offset, stored as a
// NEGATED anchor so blit(hotX,hotY) lands the frame with its offset applied.
bool loadAnl(const std::string& path, std::vector<Sprite>& out, int count) {
    std::vector<uint8_t> d;
    if (!slurp(path, d) || d.size() < 10) return false;
    auto rd16 = [&](size_t o) { return (int)(d[o] | (d[o + 1] << 8)); };
    size_t off = 2;
    out.clear();
    for (int i = 0; i < count; i++) {
        if (off + 8 > d.size()) return false;
        int w = rd16(off), h = rd16(off + 2);
        int fx = (int16_t)rd16(off + 4), fy = (int16_t)rd16(off + 6);
        off += 8;
        if (w <= 0 || h <= 0 || w > 320 || h > 200) return false;
        std::vector<uint8_t> px((size_t)w * h, 0);
        size_t n = 0, need = (size_t)w * h;
        while (n < need && off < d.size()) {
            uint8_t b = d[off++];
            if (b != 0) {
                px[n++] = b;
            } else {
                if (off >= d.size()) return false;
                n += d[off++];  // run of transparent pixels
                if (n > need) return false;
            }
        }
        if (n != need) return false;
        Sprite s;
        s.adopt(w, h, -fx, -fy, std::move(px));
        out.push_back(std::move(s));
    }
    return true;
}

void Sprite::blit(uint8_t* dst, int dstW, int dstH, int x, int y, const Palette& pal) const {
    int ox = x - ax_, oy = y - ay_;  // anchor placement
    for (int sy = 0; sy < h_; sy++) {
        int dy = oy + sy;
        if (dy < 0 || dy >= dstH) continue;
        for (int sx = 0; sx < w_; sx++) {
            uint8_t idx = px_[sy * w_ + sx];
            if (idx == 0) continue;  // transparent
            int dx = ox + sx;
            if (dx < 0 || dx >= dstW) continue;
            uint8_t* o = dst + (dy * dstW + dx) * 4;
            o[0] = pal.rgb[idx][0];
            o[1] = pal.rgb[idx][1];
            o[2] = pal.rgb[idx][2];
            o[3] = 255;
        }
    }
}

#include "sprite.h"
#include <cstdio>

static bool slurp(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n < 0) { std::fclose(f); return false; }
    out.resize((size_t)n);
    size_t got = std::fread(out.data(), 1, (size_t)n, f);
    std::fclose(f);
    return got == (size_t)n;
}

bool Palette::load(const std::string& path) {
    std::vector<uint8_t> d;
    if (!slurp(path, d) || d.size() < 768) return false;
    for (int i = 0; i < 256; i++) {
        rgb[i][0] = (uint8_t)(d[i * 3 + 0] << 2);   // 6-bit VGA -> 8-bit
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

void Sprite::blit(uint8_t* dst, int dstW, int dstH, int x, int y, const Palette& pal) const {
    int ox = x - ax_, oy = y - ay_;   // anchor placement
    for (int sy = 0; sy < h_; sy++) {
        int dy = oy + sy;
        if (dy < 0 || dy >= dstH) continue;
        for (int sx = 0; sx < w_; sx++) {
            uint8_t idx = px_[sy * w_ + sx];
            if (idx == 0) continue;   // transparent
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

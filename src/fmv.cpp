#include "fmv.h"

#include <algorithm>

namespace {

int rd16(const uint8_t* p) { return p[0] | p[1] << 8; }

struct Tiles {
    int w, h, cols, rows;
    int control, index;  // where the two streams start in the payload
};
constexpr Tiles DELTA[3] = {{3, 3, 106, 66, 0x900, 0xc9c}, {2, 2, 159, 99, 0x400, 0xbbc}, {2, 3, 159, 66, 0x600, 0xb28}};
constexpr Tiles WHOLE = {3, 3, 106, 66, 0, 0x900};

// One control bit per tile, highest first, each row starting on a new byte: set means the tile changes.
void decode(Screen& scr, const uint8_t* p, int n, const Tiles& t, bool whole, uint8_t half) {
    const uint8_t *control = p + t.control, *index = p + t.index, *end = p + n;
    const uint8_t* controlEnd = std::min(end, p + t.index);
    for (int r = 0; r < t.rows; r++) {
        int bits = 0, left = 0;
        for (int c = 0; c < t.cols; c++) {
            if (!whole) {
                if (left == 0) {
                    if (control >= controlEnd) return;
                    bits = *control++;
                    left = 8;
                }
                left--;
                bits <<= 1;
                if (!(bits & 0x100)) continue;
            }
            if (index >= end) return;
            const uint8_t* tile = p + *index++ * t.w * t.h;
            uint8_t* to = &scr.px[(size_t)(Fmv::TOP + r * t.h) * Screen::W + c * t.w];
            for (int y = 0; y < t.h; y++, to += Screen::W)
                for (int x = 0; x < t.w; x++) to[x] = *tile++ | half;
        }
    }
}

}  // namespace

bool Fmv::open(std::shared_ptr<DataFile> file, uint32_t offset, uint8_t half) {
    uint8_t h[20];
    file_ = std::move(file);
    more_ = false;
    if (!file_ || file_->read(offset, h, 20) != 20 || rd16(h) != 0x5777) return false;
    frames_ = rd16(h + 12);
    more_ = rd16(h + 16) != 0;
    size_ = rd16(h + 18);
    pos_ = offset + 4 + rd16(h + 2);
    half_ = half;
    return true;
}

bool Fmv::step(Screen& scr) {
    targets_ = {};
    damage_ = 0;
    sound_.clear();
    if (!more_ || size_ < 4) return false;
    block_.resize((size_t)size_);
    if (file_->read(pos_, block_.data(), (uint32_t)size_) != (uint32_t)size_) return false;
    pos_ += (uint32_t)size_;

    int end = size_ - 4;
    for (int o = 0; o + 4 <= end;) {
        int tag = rd16(&block_[o]), n = rd16(&block_[o + 2]) - 4;
        const uint8_t* p = &block_[o] + 4;
        if (n < 0 || o + 4 + n > end) break;
        o += 4 + n;
        switch (tag) {
            case 0x100:
                if (n >= WHOLE.index) decode(scr, p, n, WHOLE, true, half_);
                break;
            case 0x101:
            case 0x102:
            case 0x103:
                if (n >= DELTA[tag - 0x101].index) decode(scr, p, n, DELTA[tag - 0x101], false, half_);
                break;
            case 0x200:
                sound_.insert(sound_.end(), p, p + n);
                break;
            case 0x300:
                for (int i = 0, to = (p[0] | half_) * 3; i < rd16(p + 2) * 3 && 4 + i < n; i++)
                    scr.dac[(size_t)(to + i) % scr.dac.size()] = p[4 + i] & 0x3f;
                break;
            case 0x400:
                while (n >= 10) {
                    Target t{rd16(p + 2), rd16(p + 4), rd16(p + 6), rd16(p + 8), p + 10};
                    size_t mask = (size_t)t.w * (size_t)t.h / 8;
                    if (mask > (size_t)(n - 10)) break;
                    int id = rd16(p), used = 10 + (int)mask;
                    if (id < 4) targets_[id] = t;
                    p += used;
                    n -= used;
                }
                break;
            case 0x401:
                if (n >= 2) damage_ = (int16_t)rd16(p);
                break;
        }
    }
    more_ = rd16(&block_[end]) != 0;
    size_ = rd16(&block_[end + 2]);
    return true;
}

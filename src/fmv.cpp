#include "fmv.h"
#include <cstring>

static inline uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

bool Fmv::open(const std::string& path) {
    close();
    f_ = std::fopen(path.c_str(), "rb");
    if (!f_) return false;
    if (!readHeaderHere()) { close(); return false; }   // segment 0 starts at offset 0
    return true;
}

bool Fmv::seekSegment(uint32_t offset) {
    if (!f_) return false;
    if (std::fseek(f_, (long)offset, SEEK_SET) != 0) return false;
    return readHeaderHere();
}

// Read the 20-byte segment header at the current file position and prime the
// block chain. Resets the framebuffer/palette so a segment always starts clean
// (each segment opens with an intra keyframe + palette).
bool Fmv::readHeaderHere() {
    uint8_t hdr[20];
    if (std::fread(hdr, 1, 20, f_) != 20) return false;
    if (rd16(hdr) != 0x5777) return false;   // magic "wW"
    fps_ = rd16(hdr + 10); if (fps_ <= 0) fps_ = 15;
    blockSize_ = rd16(hdr + 18);      // total size of block 0 incl. its 4-byte trailer
    hasNext_ = rd16(hdr + 16) != 0;   // header's copy of block[0].has_next
    std::memset(fb_, 0, sizeof fb_);
    std::memset(pal_, 0, sizeof pal_);
    audio_.clear();
    started_ = true;
    eof_ = false;
    return true;
}

void Fmv::close() {
    if (f_) { std::fclose(f_); f_ = nullptr; }
    started_ = false;
    eof_ = true;
    audio_.clear();
    block_.clear();
}

bool Fmv::nextFrame() {
    if (!started_ || eof_) return false;
    marker0401_ = -1;   // reset per presented frame; accumulates across any blocks consumed for it
    target_.valid = false;
    while (!eof_) {
        if (readBlock()) return true;   // this block presented a video frame
    }
    return false;
}

// Read one whole block (blockSize_ bytes incl. trailer), walk its records, and
// return whether a video frame was decoded. Sets eof_ once the last block's
// trailer says has_next == 0.
bool Fmv::readBlock() {
    if (blockSize_ < 4) { eof_ = true; return false; }
    block_.resize(blockSize_);
    if (std::fread(block_.data(), 1, blockSize_, f_) != blockSize_) { eof_ = true; return false; }

    const uint8_t* buf = block_.data();
    uint32_t region = blockSize_ - 4;   // record bytes before the trailer
    uint32_t off = 0;
    bool gotVideo = false;

    while (off + 4 <= region) {
        uint16_t tag = rd16(buf + off);
        uint16_t sz = rd16(buf + off + 2);
        if (sz < 4 || off + sz > region) break;   // malformed; stop this block
        const uint8_t* pl = buf + off + 4;
        uint32_t plsz = (uint32_t)sz - 4;

        switch (tag) {
            case 0x0300: {  // palette: [u16 start][u16 count][count*3 6-bit RGB]
                if (plsz >= 4) {
                    uint16_t start = rd16(pl), count = rd16(pl + 2);
                    for (uint32_t i = 0; i < count && 4 + i * 3 + 2 < plsz && start + i < 256; i++) {
                        pal_[start + i][0] = (uint8_t)(pl[4 + i * 3 + 0] << 2);
                        pal_[start + i][1] = (uint8_t)(pl[4 + i * 3 + 1] << 2);
                        pal_[start + i][2] = (uint8_t)(pl[4 + i * 3 + 2] << 2);
                    }
                }
                break;
            }
            case 0x0100: decodeIntra(pl, plsz); gotVideo = true; break;
            case 0x0101: decodeDelta(pl, plsz, 3, 3, 106, 66, 256 * 9, 0x327 * 4); gotVideo = true; break;
            case 0x0102: decodeDelta(pl, plsz, 2, 2, 159, 99, 256 * 4, 0x2ef * 4); gotVideo = true; break;
            case 0x0103: decodeDelta(pl, plsz, 2, 3, 159, 66, 256 * 6, 0x2ca * 4); gotVideo = true; break;
            case 0x0200: audio_.insert(audio_.end(), pl, pl + plsz); break;   // 8-bit unsigned mono PCM
            case 0x0401: marker0401_ = (plsz >= 2) ? (int)rd16(pl) : 0; break;  // fight event (damage?) - diagnostic
            case 0x0400: {   // per-frame shootable target: [0,x,y,w,h] + 1bpp mask (w/8 bytes/row, h rows)
                if (plsz >= 10) {
                    target_.x = (int)rd16(pl + 2);
                    target_.y = (int)rd16(pl + 4);
                    target_.w = (int)rd16(pl + 6);
                    target_.h = (int)rd16(pl + 8);
                    uint32_t bpr = (uint32_t)target_.w / 8;
                    uint32_t need = bpr * (uint32_t)target_.h;
                    uint32_t avail = plsz - 10;
                    target_.mask.assign(pl + 10, pl + 10 + (need < avail ? need : avail));
                    target_.valid = target_.w > 0 && target_.h > 0;
                }
                break;
            }
            default: break;   // other records ignored for playback
        }
        off += sz;
    }

    // trailer: [u16 has_next][u16 next_block_size]
    hasNext_ = rd16(buf + region) != 0;
    uint16_t nextSize = rd16(buf + region + 2);
    if (!hasNext_) eof_ = true;
    else blockSize_ = nextSize;
    return gotVideo;
}

// Intra: every tile emitted from the index stream. 3x3 tiles, 9-byte codebook, 106x66 grid.
void Fmv::decodeIntra(const uint8_t* pl, uint32_t plsz) {
    const uint8_t* cb = pl;
    const uint8_t* idx = pl + 256 * 9;
    uint32_t navail = (plsz > 256 * 9) ? plsz - 256 * 9 : 0;
    for (int r = 0; r < 66; r++)
        for (int c = 0; c < 106; c++) {
            uint32_t ii = (uint32_t)r * 106 + c;
            if (ii >= navail) return;
            const uint8_t* e = cb + idx[ii] * 9;
            for (int ty = 0; ty < 3; ty++)
                for (int tx = 0; tx < 3; tx++) {
                    int px = c * 3 + tx, py = r * 3 + ty;
                    if (px < FB_STRIDE && py < 200) fb_[py * FB_STRIDE + px] = e[ty * 3 + tx];
                }
        }
}

// Delta: per-row byte-aligned control bitstream (MSB-first) gates each tile.
// bit set = emit new tile from the index stream; clear = keep previous frame's tile.
// CRITICAL: the control byte counter resets at every row start (per-row alignment);
// consuming bits continuously across rows produces a progressive horizontal shear.
void Fmv::decodeDelta(const uint8_t* pl, uint32_t plsz, int tw, int th,
                      int cols, int rows, uint32_t ctrlOff, uint32_t idxOff) {
    int entry = tw * th;
    const uint8_t* cb = pl;
    const uint8_t* ctrl = pl + ctrlOff;
    const uint8_t* idx = pl + idxOff;
    const uint8_t* end = pl + plsz;
    uint8_t acc = 0;
    for (int r = 0; r < rows; r++) {
        int nbits = 0;   // reset per row: discard leftover bits of the last ctrl byte
        for (int c = 0; c < cols; c++) {
            if (nbits == 0) {
                if (ctrl >= pl + idxOff) return;
                acc = *ctrl++;
                nbits = 8;
            }
            int bit = acc & 0x80;
            acc <<= 1;
            nbits--;
            if (bit) {
                if (idx >= end) return;
                const uint8_t* e = cb + (*idx++) * entry;
                for (int ty = 0; ty < th; ty++)
                    for (int tx = 0; tx < tw; tx++) {
                        int px = c * tw + tx, py = r * th + ty;
                        if (px < FB_STRIDE && py < 200) fb_[py * FB_STRIDE + px] = e[ty * tw + tx];
                    }
            }
        }
    }
}

void Fmv::toRGBA(uint8_t* out) const {
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++) {
            uint8_t i = fb_[y * FB_STRIDE + x];
            uint8_t* o = out + (y * WIDTH + x) * 4;
            o[0] = pal_[i][0];
            o[1] = pal_[i][1];
            o[2] = pal_[i][2];
            o[3] = 255;
        }
}

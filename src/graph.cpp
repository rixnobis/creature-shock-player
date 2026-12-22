#include "graph.h"

#include <cstdio>

bool Graph::load(const GameData& d, int level) {
    std::string n = std::to_string(level);
    Bytes pos;
    if (!d.load("BIN/_LEV" + n + ".B32", b32_) || !d.load("LEVEL" + n + ".POS", pos)) return false;
    pos_.clear();
    for (size_t i = 0; i + 4 <= pos.size(); i += 4)
        pos_.push_back(pos[i] | pos[i + 1] << 8 | pos[i + 2] << 16 | (uint32_t)pos[i + 3] << 24);
    return !b32_.empty() && !pos_.empty();
}

Graph::Entry Graph::at(uint32_t node, int index) const {
    uint32_t o = node + (uint32_t)index * 8;
    if (!valid(o)) return {};
    const uint8_t* p = &b32_[o];
    return {(uint16_t)(p[0] | p[1] << 8), (int16_t)(p[2] | p[3] << 8),
            (int32_t)(p[4] | p[5] << 8 | p[6] << 16 | (uint32_t)p[7] << 24)};
}

uint32_t Graph::zones(uint32_t node) const {
    uint32_t mask = 0;
    for (int i = 0;; i++) {
        Entry e = at(node, i);
        if (e.op == op::End) return mask;
        if (e.op >> 8 == 1) mask |= e.op & 0xff;
    }
}

uint32_t Graph::zoneAt(int x, int y, uint32_t z) {
    auto edge = [&]() -> uint32_t {
        if ((z & 0x20) && y <= 9) return 0x120;
        if ((z & 0x40) && y >= 0xbf) return 0x140;
        return 0;
    };
    if (x < 20) return z & 0x02 ? 0x102 : edge();
    if (x < 80) return 0;
    if (x < 160) {
        if (z & 0x08) return 0x108;
        if (uint32_t e = edge()) return e;
        return z & 0x01 ? 0x101 : 0;
    }
    if (x < 240) {
        if (uint32_t e = edge()) return e;
        return z & 0x01 ? 0x101 : z & 0x10 ? 0x110 : 0;
    }
    if (x < 300) return 0;
    return z & 0x04 ? 0x104 : edge();
}

std::string Graph::describe(uint32_t node) const {
    std::string out;
    char s[96];
    for (int i = 0;; i++) {
        Entry e = at(node, i);
        std::snprintf(s, sizeof s, "  %04x: %04x %5d %08x\n", node + i * 8, e.op, e.param, (unsigned)e.operand);
        out += s;
        if (e.op == op::End) return out;
    }
}

#include "level.h"

#include <cstdio>

static bool readFile(const std::string& path, std::vector<uint8_t>& out) {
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

bool Level::load(const std::string& b32Path, const std::string& posPath) {
    if (!readFile(b32Path, b32_)) return false;
    std::vector<uint8_t> pos;
    if (!readFile(posPath, pos)) return false;
    pos_.clear();
    pos_.reserve(pos.size() / 4);
    for (size_t i = 0; i + 4 <= pos.size(); i += 4) {
        uint32_t v = (uint32_t)pos[i] | ((uint32_t)pos[i + 1] << 8) | ((uint32_t)pos[i + 2] << 16) |
                     ((uint32_t)pos[i + 3] << 24);
        pos_.push_back(v);
    }
    return !b32_.empty() && !pos_.empty();
}

Level::Entry Level::at(uint32_t off) const {
    Entry e{0, 0, 0};
    if (!valid(off)) return e;
    const uint8_t* p = b32_.data() + off;
    e.op = (uint16_t)(p[0] | (p[1] << 8));
    e.param = (uint16_t)(p[2] | (p[3] << 8));
    e.operand = (int32_t)((uint32_t)p[4] | ((uint32_t)p[5] << 8) | ((uint32_t)p[6] << 16) | ((uint32_t)p[7] << 24));
    return e;
}

uint32_t Level::activeZones(uint32_t nodeOff) const {
    uint32_t mask = 0;
    for (uint32_t o = nodeOff; valid(o); o += 8) {
        Entry e = at(o);
        if (e.isTerminator()) break;
        if (e.isZone()) mask |= (e.op & 0xff);
    }
    return mask;
}

// Verbatim port of qte_classify_zone@0x10f80. The branch tree is the spec; do not
// "simplify" it - the column/corner gating is exact game behavior.
uint32_t Level::classifyZone(int x, int y, uint32_t m) {
    if (x < 0x14) {  // left edge column
        if (m & 0x102) return 0x102;
        if ((m & 0x120) && y <= 9) return 0x120;     // top-left corner
        if ((m & 0x140) && y >= 0xbf) return 0x140;  // bottom-left corner
        return 0;
    } else if (x < 0x50 || x > 0x9f) {
        if (x < 0xa0 || x > 0xef) {
            if (x < 300) return 0;        // [0x14,0x50) and [0xf0,300): dead columns
            if (m & 0x104) return 0x104;  // right edge (x>=300)
            if ((m & 0x120) && y <= 9) return 0x120;
            if ((m & 0x140) && y >= 0xbf) return 0x140;
            return 0;
        } else {  // x in [0xa0,0xef]: center-right band
            if ((m & 0x120) && y <= 9) return 0x120;
            if ((m & 0x140) && y >= 0xbf) return 0x140;
            if (m & 0x101) return 0x101;
            if (m & 0x110) return 0x110;
            return 0;
        }
    } else {  // x in [0x50,0xa0): center-left band
        if (m & 0x108) return 0x108;
        if ((m & 0x120) && y <= 9) return 0x120;
        if ((m & 0x140) && y >= 0xbf) return 0x140;
        if (m & 0x101) return 0x101;
        return 0;
    }
}

static const char* zoneName(uint16_t op) {
    switch (op) {
        case 0x100:
            return "Z_ANY";
        case 0x101:
            return "Z_b0";
        case 0x102:
            return "Z_b1";
        case 0x104:
            return "Z_b2";
        case 0x108:
            return "Z_b3";
        case 0x110:
            return "Z_b4";
        case 0x120:
            return "Z_b5";
        case 0x140:
            return "Z_b6";
        default:
            return "Z_?";
    }
}

void Level::dump(int maxFightNodes) const {
    std::printf("== _LEV.B32 %zu bytes (%zu entries) | .POS %d segments ==\n", b32_.size(), b32_.size() / 8,
                posCount());

    auto ptr = [&](int32_t v) -> const char* {
        static char buf[32];
        if (v >= 0 && (size_t)v < b32_.size() && (v % 8) == 0)
            std::snprintf(buf, sizeof buf, "node@0x%04x", v);
        else if (v == -1 || v == 0xffff)
            std::snprintf(buf, sizeof buf, "END");
        else
            std::snprintf(buf, sizeof buf, "data=0x%x", (uint32_t)v);
        return buf;
    };

    // EXPLORE section: leading 0x06xx pairs {marker/seg}+{destination}
    std::printf("\n-- explore nav (0x06xx pairs) --\n");
    uint32_t o = 0;
    for (; valid(o);) {
        Entry e = at(o);
        if (e.family() != 6) break;
        if ((e.op == 0x607 || e.op == 0x608) && valid(o + 8)) {
            Entry d = at(o + 8);
            std::printf("  @0x%03x %-5s play .POS[0x%x] -> %s\n", o, e.op == 0x608 ? "ENTER" : "EXIT", e.param,
                        ptr(d.operand));
            o += 16;
        } else {
            o += 8;
        }
    }

    // FIGHT nodes: runs ending at op==0
    std::printf("\n-- fight/QTE nodes (grouped to op==0), first %d --\n", maxFightNodes);
    int shown = 0;
    uint32_t nodeStart = o;
    std::string line;
    char tmp[128];
    for (; valid(o) && shown < maxFightNodes; o += 8) {
        Entry e = at(o);
        if (e.op == 0) {
            std::printf("  node@0x%04x: %s | END\n", nodeStart, line.c_str());
            line.clear();
            nodeStart = o + 8;
            shown++;
            continue;
        }
        if (!line.empty()) line += " | ";
        if (e.isZone())
            std::snprintf(tmp, sizeof tmp, "%s(seg=.POS[0x%x]->%s)", zoneName(e.op), e.param, ptr(e.operand));
        else if (e.op >= 0x300 && e.op <= 0x314)
            std::snprintf(tmp, sizeof tmp, "ACT_0x%03x(p=0x%x,%s)", e.op, e.param, ptr(e.operand));
        else if (e.family() == 2)
            std::snprintf(tmp, sizeof tmp, "P_0x%03x=0x%x", e.op, (uint32_t)e.operand);
        else
            std::snprintf(tmp, sizeof tmp, "c0x%x(p=%u,%s)", e.op, e.param, ptr(e.operand));
        line += tmp;
    }
}

#include "program.h"

#include <algorithm>

bool Program::load(const GameData& d) {
    ok_ = false;
    Bytes f;
    if (!d.loadProgram(f)) return false;
    auto u16 = [&](size_t o) -> uint32_t { return o + 2 <= f.size() ? (uint32_t)(f[o] | f[o + 1] << 8) : 0; };
    auto u32 = [&](size_t o) -> uint32_t { return u16(o) | u16(o + 2) << 16; };
    size_t le = u32(0x3c);
    if (u32(le) != 0x454c) return false;

    uint32_t pages = u32(le + 0x14), pageSize = u32(le + 0x28), lastPage = u32(le + 0x2c);
    uint32_t objects = u32(le + 0x44), data = u32(le + 0x80);
    size_t objectTable = le + u32(le + 0x40), fixupPages = le + u32(le + 0x68), fixups = le + u32(le + 0x6c);
    if (pageSize != 0x1000 || pages > 0x400 || objects > 16) return false;
    struct Object {
        uint32_t size, base, first, count;
    };
    std::vector<Object> obj;
    for (uint32_t i = 0; i < objects; i++) {
        size_t o = objectTable + i * 24;
        obj.push_back({u32(o), u32(o + 4), u32(o + 12), u32(o + 16)});
        if (obj[i].base > 0x200000 || obj[i].size > 0x200000 || obj[i].first == 0) return false;
        mem_.resize(std::max<size_t>(mem_.size(), obj[i].base + std::max(obj[i].size, obj[i].count * pageSize)));
    }
    for (const Object& o : obj)
        for (uint32_t k = 0; k < o.count; k++) {
            uint32_t page = o.first - 1 + k;
            size_t from = data + (size_t)page * pageSize, n = page + 1 < pages ? pageSize : lastPage;
            if (n > pageSize || from + n > f.size()) return false;
            std::copy_n(f.begin() + (long)from, n, mem_.begin() + (long)(o.base + k * pageSize));
        }
    // Pointers to other places in the program. They are the only fixups the tables need.
    for (const Object& o : obj)
        for (uint32_t k = 0; k < o.count; k++) {
            size_t p = fixups + u32(fixupPages + (o.first - 1 + k) * 4), end = fixups + u32(fixupPages + (o.first + k) * 4);
            end = std::min(end, f.size());
            while (p + 7 <= end) {
                int source = f[p], flags = f[p + 1], offset = (int16_t)u16(p + 2);
                uint32_t object = f[p + 4];
                p += 5;
                if ((source & 15) == 2) continue;
                uint32_t target = flags & 0x10 ? u32(p) : u16(p);
                p += flags & 0x10 ? 4 : 2;
                if ((source & 15) != 7 || offset < 0 || object == 0 || object > obj.size()) continue;
                uint32_t value = obj[object - 1].base + target;
                size_t to = o.base + k * pageSize + (size_t)offset;
                for (int i = 0; i < 4 && to + i < mem_.size(); i++) mem_[to + i] = (uint8_t)(value >> 8 * i);
            }
        }
    ok_ = text(0x70153) == "PANEL.SPR" && text((uint32_t)at(0x746bc)) == "LEVEL1.DAT";
    return ok_;
}

int32_t Program::at(uint32_t a, int index) const {
    a += (uint32_t)index * 4;
    if ((size_t)a + 4 > mem_.size()) return 0;
    return (int32_t)(mem_[a] | mem_[a + 1] << 8 | mem_[a + 2] << 16 | (uint32_t)mem_[a + 3] << 24);
}

std::string Program::text(uint32_t a) const {
    std::string s;
    while (a < mem_.size() && mem_[a] != 0) s += (char)mem_[a++];
    return s;
}

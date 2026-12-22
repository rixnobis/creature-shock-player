// Sprites and background pictures: their files, and how they get into the picture; the display list of a frame.
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string>

#include "functions.h"
#include "raster.h"

namespace fly {

// ---- .ANL files ----

[[noreturn]] static void damaged(const std::string& file) { throw std::runtime_error("damaged file: FLY/" + file); }

// Reads a sprite's pictures: a count, then for each one w, h, the hot spot and the pixels, where a 0 is followed by the
// length of a run of zeros. Always answers false.
bool loadSprite(SpriteDef* def) {
    if (def->flagBytes[1] & 0x80) return false;
    char name[32];
    snprintf(name, sizeof(name), "%s.ANL", def->file.get());
    const File file = readFile(8, name);
    i16 count = 0;
    if (file.size >= 2) memcpy(&count, file.data, 2);
    if (count <= 0 || u32(count) != def->celCount) damaged(name);
    u8* const packed = static_cast<u8*>(allocateClear(file.size - 2));
    memcpy(packed, file.data + 2, file.size - 2);
    const u8* from = packed;
    const u8* const end = packed + file.size - 2;
    Cel* cel = def->cels;
    for (u32 i = 0; i < def->celCount; i++, cel++) {
        if (end - from < 8) damaged(name);
        Face* face = static_cast<Face*>(allocateClear(sizeof(Face)));
        cel->face = face;
        Image* image = static_cast<Image*>(allocateClear(sizeof(Image)));
        face->image = image;
        memcpy(image, from, 8);
        from += 8;
        i32 left = image->w * image->h;
        if (image->w <= 0 || image->h <= 0) damaged(name);
        u8* to = static_cast<u8*>(allocateClear(left));
        image->pixels = to;
        while (left) {
            if (from >= end) damaged(name);
            i32 run = 1;
            const u8 c = *from++;
            if (!c) run = std::min<i32>(*from++, left);
            memset(to, c, run);
            to += run;
            left -= run;
        }
        // The texture's corners, in the order of setCorners().
        const i32 w = image->w - 1, h = image->h - 1;
        const i32 uv[8] = {0, 0, w, 0, w, h, 0, h};
        memcpy(face->uv, uv, sizeof(uv));
    }
    release(packed);
    def->flagBytes[1] |= 0x80;
    return false;
}

// Bug of the original: only cels with a mark in `unknown14` are given back, and nothing sets one. The pictures leak.
bool unloadSprite(SpriteDef* def) {
    if (!(def->flagBytes[1] & 0x80)) return true;
    Cel* cel = def->cels;
    for (u32 i = 0; i < def->celCount; i++, cel++) {
        if (!cel->face || !u8(cel->unknown14[0])) continue;
        release(cel->face->image->pixels);
        release(cel->face->image);
        release(cel->face);
        cel->face = nullptr;
    }
    def->flagBytes[1] &= 0x7f;
    return true;
}

// ---- Scaled sprites ----

namespace {
// Shares out `scale` / 256 pixels for every source pixel: each takes the whole part and now and then one more.
struct Spread {
    u32 scale;
    u32 rest = 0x80;
    i32 next() {
        rest = (rest & 0xff) + (scale & 0xff);
        return (scale >> 8) + (rest >> 8);
    }
};
}  // namespace

static u8* run(u8* to, u8 colour, i32 length) {
    if (colour)
        for (i32 i = 0; i < length; i++) to[i] = colour;
    return to + length;
}

// At its own size or larger, always the whole height; the left and right borders cut through a source pixel.
static void enlarge(i32 x, i32 y, u32 scale, i32 w, i32 h, const u8* pixels, u8* picture) {
    const i16 left = x, top = y;
    const i16 right = left + ((u16(w) * scale) >> 8) - 1, bottom = top + ((u16(h) * scale) >> 8) - 1;
    if (left >= ScreenWidth || right < 0 || top >= ScreenHeight || bottom < 0) return;
    const bool cut = left < 0 || right >= ScreenWidth;

    // A row is: `lead` pixels of the column that the left border cuts, `full` columns, `tail` pixels of one more.
    Spread across{scale};
    i32 lead = 0, full = w, tail = 0;
    if (cut) {
        i32 column = -1;
        for (i32 over = -left; over > 0;) {
            lead = across.next();
            column++;
            const i32 gone = lead < over ? lead : over;
            lead -= gone;
            over -= gone;
        }
        if (left < 0) x = 0;
        const i32 first = column + 1;
        pixels += column;

        Spread ahead = across;
        i32 have = lead, used = 0;
        for (i32 room = ScreenWidth - (left < 0 ? 0 : left); room > 0;) {
            if (!have) {
                column++;
                have = ahead.next();
                used = 0;
            }
            const i32 more = have < room ? have : room;
            have -= more;
            used += more;
            room -= more;
        }
        if (!have) {
            column++;
            used = 0;
        }
        if (column >= w) {
            column = w;
            used = 0;
        }
        full = column - first;
        tail = used;
    }

    u32 to = addressOf(picture) + y * ScreenWidth + x;
    Spread down{(scale * RowScale >> 8) & 0xffff};
    for (; h > 0; h--, pixels += w) {
        for (i32 n = down.next(); n > 0; n--, y++) {
            if (y >= ScreenHeight) return;
            if (y < 0) {
                // The original adds this in 16 bits when the sprite is not cut at the sides. It then loses the sprite
                // if the picture happens to lie across a multiple of 64 KB in its memory.
                to += ScreenWidth;
                continue;
            }
            const u8* from = pixels;
            u8* p = mem + to;
            if (cut) {
                p = run(p, *from, lead);
                from++;
            }
            Spread s = across;
            for (i32 i = 0; i < full; i++) {
                const i32 length = s.next();
                p = run(p, *from++, length);
            }
            if (tail) run(p, *from, tail);
            to += ScreenWidth;
        }
    }
}

// Smaller than its own size: source pixels are left out.
static void reduce(i32 x, i32 y, u32 scale, i32 w, i32 h, const u8* pixels, u8* picture) {
    const u32 rowScale = scale * RowScale >> 8;
    // 0x10000 / i for i up to 256: how far to go in the source for one pixel, in 1/256.
    auto inverse = [](u32 i) { return u32(at<u16>(0x7497a + 2 * i)); };
    const u32 xStep = inverse(scale), yStep = inverse(rowScale);

    i32 left = i16(x), top = i16(y);
    i32 columns = i16(u16(w) * scale >> 8), rows = i16(u16(h) * rowScale >> 8);
    if (columns <= 0 || rows <= 0) return;
    // How many pixels are cut off at the start, in the source.
    auto skipped = [](i32 pixels, u32 step) { return u16((u32(pixels) * step >> 8) + (step >> 9)); };
    const i32 cutRows = top < 0 ? -top : 0, cutColumns = left < 0 ? -left : 0;
    rows -= cutRows;
    columns -= cutColumns;
    top += cutRows;
    left += cutColumns;
    if (rows > ScreenHeight - top) rows = ScreenHeight - top;
    if (columns > ScreenWidth - left) columns = ScreenWidth - left;
    if (columns <= 0 || rows <= 0) return;

    pixels += u16(skipped(cutRows, yStep) * w) + skipped(cutColumns, xStep);
    u8* to = picture + top * ScreenWidth + left;
    const u32 width = u8(w);  // of the source row: 255 at most
    u32 yPart = 0;
    for (; rows; rows--, to += ScreenWidth) {
        u32 at = 0;
        for (i32 i = 0; i < columns; i++, at += xStep)
            if (const u8 c = pixels[at >> 8]) to[i] = c;
        yPart += yStep & 0xff;
        pixels += u16(width * (yStep >> 8)) + (yPart >> 8) * width;
        yPart &= 0xff;
    }
}

void zoomImage(i32 x, i32 y, u32 scale, i32 w, i32 h, const u8* pixels, u8* picture) {
    if (i16(scale) >= 0x100)
        enlarge(x, y, u16(scale), w, h, pixels, picture);
    else
        reduce(x, y, u16(scale), w, h, pixels, picture);
}

// Puts an image with its hot spot at x, y. 0x100 is its own size.
void drawSprite(const Image* image, i32 x, i32 y, u32 scale) {
    scale = u16(scale);
    if (scale > 0x7fff) return;
    const i16 hotX = i32(scale * image->ax) >> 8;
    const i16 hotY = i32(u16(scale * RowScale >> 8) * image->ay) >> 8;
    zoomImage(i16(x) - hotX, i16(y) - hotY, scale, image->w, image->h, image->pixels, spritePicture);
}

// ---- Background pictures ----

// `file` may come with a path; the file is looked for in the game's own place.
i32 loadPicture(Picture* p, const char* file) {
    const std::string path = file, name = path.substr(path.find_last_of("/\\") + 1);
    const File f = readFile(8, name.c_str());
    if (f.size < 4) damaged(name);
    memcpy(p, f.data, 4);
    const u32 size = p->w * p->h;
    p->pixels = static_cast<u8*>(allocate(size));
    if (!p->pixels) return 0;
    memcpy(p->pixels, f.data + 4, size < f.size - 4 ? size : f.size - 4);
    return 1;
}

// Fills the screen from x, y of the picture; the rows below its end are black.
void copyPicture(i32 x, i32 y, i32 w, i32 h, const u8* pixels, u8* to) {
    // Bug of the original: the offset of the row has 16 bits, beyond 64 KB it starts again at the top.
    const u8* from = pixels + x + ((y & 0xffff0000) | u16(y * w));
    const i32 rows = h - y < ScreenHeight ? h - y : ScreenHeight;
    for (i32 i = 0; i < rows; i++, from += w, to += ScreenWidth) memcpy(to, from, ScreenWidth);
    memset(to, 0, (ScreenHeight - rows) * ScreenWidth);
}

void showPicture(const Picture* p, i32 x, i32 y, u8* to) { copyPicture(x, y, p->w, p->h, p->pixels, to); }

// ---- The display list ----

void setCorners(Face* face, const i32* corners) { memcpy(face->corner(0), corners, 8 * sizeof(i32)); }

void blankOut(Face* face) {
    face->next = nullptr;
    face->flags = 0;
}

void setUpFaces() {
    clearDisplayList();
    blankOut(&blankFace);
    Face* face = &firstFace;
    for (i32 i = 0; i < MaxFaces; i++) {
        face[i] = blankFace;
        face[i].next = face + i + 1;
    }
}

// The store is never checked for its end (MaxFaces).
Face* newFace() { return &firstFace + usedFaces++; }

void clearDisplayList() {
    if (usedFaces) {
        Face* last = &firstFace + usedFaces - 1;
        last->flagBytes[0] &= 0x7f;
        last->next = last + 1;
    }
    usedFaces = 0;
    listedFaces = 0;
    firstLink = &displayList;
    lastLink = &displayList;
}

void addToDisplayList(Face* face) {
    *lastLink = face;
    lastLink = &face->next;
    listedFaces++;
}

// With an empty list this marks the bytes behind the list's head instead of a face, which nothing reads.
void endDisplayList() {
    reinterpret_cast<Face*>(lastLink.get())->flagBytes[0] |= 0x80;
    *lastLink = nullptr;
}

void drawDisplayList() {
    if (!listedFaces) return;
    for (Face* face = *firstLink; face; face = face->next) {
        if (face->flags & 8) {
            Vec& at = face->at;
            at.x = shrinkX(at.x);
            at.y = shrinkY(at.y * RowScale >> 8);
            at.z = shrink(at.z);
            drawSprite(face->image, at.x, at.y, at.z);
            continue;
        }
        for (i32 i = 0; i < 4; i++) face->corner(i)[1] = face->corner(i)[1] * RowScale >> 8;
        if ((face->flags & 5) && face->image) {
            Corner corners[4];
            for (i32 i = 0; i < 4; i++)
                corners[i] = {face->corner(i)[0], face->corner(i)[1], face->uv[2 * i], face->uv[2 * i + 1]};
            texturePolygon(backbuffer, face->image, 4, corners);
        } else if (face->flags & 7)
            fillPolygon(backbuffer, face->flagBytes[1], 4, face->corner(0));
    }
}

}  // namespace fly

// Polygons: clipping, flat and textured filling. This is where the time of a frame goes.
#include "raster.h"

#include <cmath>
#include <utility>

#include "functions.h"

namespace fly {

u32 squareRoot(u32 v) { return u32(std::sqrt(double(v))); }

// ---- Clipping ----

// Cuts the edges at one border of the picture. `along` is the coordinate that is tested (x or y), `across` the other.
// An edge outside is dropped; the two cut points are joined by a new edge. A polygon that is not convex can cross a
// border four times. The original has no room for that and overwrites its variables; here the first two points count.
template <i32 Corner::*Along, i32 Corner::*Across, i32 Limit, bool Upper>
static i32 clipAt(const Edge* from, i32 count, Edge* to, bool textured) {
    auto outside = [](const Corner& c) { return Upper ? c.*Along > Limit : c.*Along < Limit; };
    // Where the edge from `gone` to `kept` meets the border.
    auto cut = [textured](const Corner& gone, const Corner& kept, Corner& out) {
        const i32 t = (Limit - gone.*Along) * 0x10000 / (kept.*Along - gone.*Along);
        auto at = [&](i32 Corner::*m) { return ((kept.*m - gone.*m) * t >> 16) + gone.*m; };
        out.*Along = Limit;
        out.*Across = at(Across);
        if (textured) {
            out.u = at(&Corner::u);
            out.v = at(&Corner::v);
        }
    };
    Corner crossing[MaxEdges]{};
    i32 crossings = 0;
    Edge* out = to;
    for (const Edge* e = from; e < from + count; e++) {
        const bool a = outside(e->a), b = outside(e->b);
        if (a && b) continue;
        if (a) {
            cut(e->a, e->b, out->a);
            crossing[crossings++] = out->a;
            out->b = e->b;
        } else if (b) {
            cut(e->b, e->a, out->b);
            crossing[crossings++] = out->b;
            out->a = e->a;
        } else
            *out = *e;
        out++;
    }
    if (crossings) *out++ = {crossing[0], crossing[1]};
    return i32(out - to);
}

// Clips a polygon in place and takes its horizontal edges out. `edges` has room for MaxEdges.
i32 clipEdges(Edge* edges, i32 count, bool textured) {
    auto inside = [](const Corner& c) { return u32(c.x) < u32(ScreenWidth) && u32(c.y) < u32(ScreenHeight); };
    bool whole = true;
    for (i32 i = 0; i < count; i++) whole = whole && inside(edges[i].a) && inside(edges[i].b);
    if (!whole) {
        constexpr auto X = &Corner::x, Y = &Corner::y;
        Edge spare[MaxEdges]{};
        count = clipAt<X, Y, 0, false>(edges, count, spare, textured);
        count = clipAt<Y, X, 0, false>(spare, count, edges, textured);
        count = clipAt<X, Y, ScreenWidth - 1, true>(edges, count, spare, textured);
        count = clipAt<Y, X, ScreenHeight - 1, true>(spare, count, edges, textured);
    }
    i32 kept = 0;
    for (i32 i = 0; i < count; i++)
        if (edges[i].a.y != edges[i].b.y) {
            if (i != kept) edges[kept] = edges[i];
            kept++;
        }
    return kept;
}

// Clips, fits the edges into the view, turns them all downwards and sorts them by their upper end.
static i32 prepareEdges(Edge* edges, i32 count, bool textured) {
    count = clipEdges(edges, count, textured);
    for (i32 i = 0; i < count; i++) {
        Edge& e = edges[i];
        for (Corner* c : {&e.a, &e.b}) {
            c->x = shrinkX(c->x);
            c->y = shrinkY(c->y);
        }
        if (e.a.y > e.b.y) std::swap(e.a, e.b);
    }
    for (i32 i = 1; i < count; i++) {
        const Edge e = edges[i];
        i32 k = i;
        for (; k > 0 && edges[k - 1].a.y > e.a.y; k--) edges[k] = edges[k - 1];
        edges[k] = e;
    }
    return count;
}

// ---- Flat polygons ----

// Change of x for each of the rows, in 1/64 pixel. Both end pixels count, hence one more than the difference.
i32 pixelStep(i32 rows, i32 from, i32 to) {
    i32 d = to - from;
    if (d < 0) d--;
    if (d > 0) d++;
    return (d << 6) / rows;
}

void fillSpan(u8* picture, i32 x0, i32 x1, i32 y, u8 colour) {
    // Corners more than 32767 away overflow in the clipping and may come out of it outside the picture. The original
    // then writes over other memory.
    if (u32(y) >= u32(ScreenHeight)) return;
    if (x0 > x1) std::swap(x0, x1);
    memset(picture + y * ScreenWidth + x0, colour, u32(x1 - x0 + 1));
}

// `corners` are x, y pairs. The edges are used from the top down: whenever one of the two sides ends, the next edge
// takes over. Left and right are only names, the sides may cross.
void fillPolygon(u8* picture, u8 colour, i32 count, const i32* corners) {
    struct FlatSide {
        i32 x, step, bottom;
        FlatSide() : x(0), step(0), bottom(0) {}
        FlatSide(const Edge& e)
            : step(pixelStep(e.b.y - e.a.y + 1, e.a.x, e.b.x)), bottom(e.b.y) {
            x = (e.a.x << 6) + (step >> 1);
        }
    };
    Edge edges[MaxEdges]{};
    for (i32 i = 0; i < count; i++) {
        const i32* a = corners + 2 * i;
        const i32* b = i + 1 < count ? a + 2 : corners;
        edges[i] = {{a[0], a[1], 0, 0}, {b[0], b[1], 0, 0}};
    }
    count = prepareEdges(edges, count, false);
    if (!count) return;

    FlatSide right(edges[0]), left;
    i32 y = edges[0].a.y;
    for (i32 i = 1; i < count; i++) {
        const FlatSide next(edges[i]);
        if (next.bottom < right.bottom)
            left = next;
        else {
            left = right;
            right = next;
        }
        for (; y < left.bottom; y++) {
            fillSpan(picture, right.x >> 6, left.x >> 6, y, colour);
            right.x += right.step;
            left.x += left.step;
        }
    }
    fillSpan(picture, right.x >> 6, left.x >> 6, y, colour);
}

// ---- Textured polygons ----

i32 texelStep(i32 rows, i32 from, i32 to) { return (to - from) * 0x100 / rows; }

namespace {
struct Span {
    u8* to;
    i32 length;
    i16 u, v, uStep, vStep;
};
}  // namespace

// Where a row of pixels begins. The offset has 16 bits, as in all of the game's row drawing.
static u8* spanStart(u8* picture, i32 x, i32 y) { return picture + u16(y * ScreenWidth + (x >> 6)); }

// Half a step in from the end; a falling texel starts one higher.
static i16 centred(i16 at, i16 step) { return at + (step >> 1) + (step < 0 ? 0x100 : 0); }

// A row of a texture of any width. All of this is 16-bit arithmetic and wraps, and the start takes the low byte of the
// width as signed: a texture of 128 to 255 texels a row starts in the wrong place, as in the original.
void textureSpan(u8* picture, const Side* left, const Side* right, i32 y, const Image* texture) {
    const i16 length = (u16(right->x - left->x) >> 6) + 1;
    auto step = [length](i16 from, i16 to) {
        i16 d = to - from;
        if (d) d += d < 0 ? -0x100 : 0x100;
        return i16(d / length);
    };
    const i16 uStep = step(left->u, right->u), vStep = step(left->v, right->v);
    const i16 u = centred(left->u, uStep), v = centred(left->v, vStep);
    const i32 width = u16(texture->w);
    const i32 whole = i16((vStep >> 8) * width + (uStep >> 8));
    const u8* from = texture->pixels + i16(i8(width) * i8(v >> 8) + u8(u >> 8));
    u8* to = spanStart(picture, left->x, y);
    u32 uPart = u8(u), vPart = u8(v);
    for (u8* end = to + length; to != end; to++) {
        if (const u8 c = *from) *to = c;
        uPart += u8(uStep);
        vPart += u8(vStep);
        from += whole + i32(uPart >> 8) + (vPart >> 8 ? width : 0);
        uPart &= 0xff;
        vPart &= 0xff;
    }
}

// The same for a texture of 256 x 256, where u and v are the two bytes of the texel's place and wrap around.
void textureSpan256(u8* picture, const Side* left, const Side* right, i32 y, const Image* texture) {
    const i16 length = (u16(right->x - left->x) >> 6) + 1;
    // The difference has 17 bits but only 16 and the sign are divided. The original stops with a division error when
    // the quotient does not fit into 16 bits.
    auto step = [length](u16 from, u16 to) {
        i32 d = to - from;
        if (d) d += d < 0 ? -0x100 : 0x100;
        return i16(i32(u32(d < 0 ? 0xffff0000 : 0) | u16(d)) / length);
    };
    const i16 uStep = step(left->u, right->u), vStep = step(left->v, right->v);
    u16 u = centred(left->u, uStep), v = centred(left->v, vStep);
    const u8* texels = texture->pixels;
    u8* to = spanStart(picture, left->x, y);
    for (u8* end = to + length; to != end; to++) {
        if (const u8 c = texels[(v & 0xff00) | u >> 8]) *to = c;
        u += uStep;
        v += vStep;
    }
}

static Side sideOf(const Edge& e) {
    const i32 rows = e.b.y - e.a.y + 1;
    Side s;
    s.xStep = pixelStep(rows, e.a.x, e.b.x);
    s.uStep = texelStep(rows, e.a.u, e.b.u);
    s.vStep = texelStep(rows, e.a.v, e.b.v);
    s.x = i16(e.a.x << 6) + (s.xStep >> 1);
    s.u = i16(e.a.u << 8) + (s.uStep >> 1);
    s.v = i16(e.a.v << 8) + (s.vStep >> 1);
    return s;
}

void texturePolygon(u8* picture, const Image* texture, i32 count, const Corner* corners) {
    if (!count) return;
    Edge edges[MaxEdges]{};
    for (i32 i = 0; i < count; i++) edges[i] = {corners[i], corners[i + 1 < count ? i + 1 : 0]};
    count = prepareEdges(edges, count, true);
    if (!count) return;

    const auto span = texture->w == 0x100 ? textureSpan256 : textureSpan;
    Side right = sideOf(edges[0]), left{};
    i32 bottom = edges[0].b.y;  // of the right side
    i32 y = edges[0].a.y;
    auto drawRow = [&] {
        if (right.x > left.x)
            span(picture, &left, &right, y, texture);
        else
            span(picture, &right, &left, y, texture);
    };
    auto advance = [](Side& s) {
        s.x += s.xStep;
        s.u += s.uStep;
        s.v += s.vStep;
    };
    for (i32 i = 1; i < count; i++) {
        i32 until;
        if (edges[i].b.y < bottom) {
            left = sideOf(edges[i]);
            until = edges[i].b.y;
        } else {
            left = right;
            until = bottom;
            right = sideOf(edges[i]);
            bottom = edges[i].b.y;
        }
        for (; y < until; y++) {
            drawRow();
            advance(right);
            advance(left);
        }
    }
    drawRow();
}

}  // namespace fly

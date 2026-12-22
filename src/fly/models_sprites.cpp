// Objects drawn as sprites, the picture behind the canyon, and waypoints.
#include "models.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace fly {

namespace {

const Fn makeFace{0x40180}, setCorners{0x40096};
const Fn matrixOf{0x2816d}, setViewMatrix{0x28723}, rotate{0x295a8}, direction{0x28dc4}, project{0x29acd};
const Fn angleOf{0x28038};
const Fn loadSprite{0x243c3}, spinSprite{0x24a8c};
const Fn drawPicture{0x155e7};

// How many of the rising limits v has reached.
template <size_t N>
int reached(i32 v, const i32 (&limits)[N]) {
    return int(std::count_if(limits, limits + N, [&](i32 limit) { return v >= limit; }));
}

void findViewMatrix(Object* o) {
    objectMatrix = call<Matrix*>(matrixOf, o);
    call(setViewMatrix, objectMatrix, &cameraMatrix);
}

// The angle a sprite is turned by on screen.
i32 rollOfView() {
    i32 up = viewMatrix.m[1][0], right = viewMatrix.m[0][0];
    return viewMatrix.m[2][2] < 0 ? call<i32>(angleOf, up, -right) : -call<i32>(angleOf, up, right);
}

Face* pictureOf(SpriteDef* def, Cel* cel) {
    while (!cel->face) call(loadSprite, def);
    return cel->face;
}

Face* copyOfPicture(const Face* picture) {
    Face* face = call<Face*>(makeFace);
    memcpy(face->uv, picture->uv, sizeof(face->uv));
    face->image = picture->image;
    face->flags = 1;
    return face;
}

u32 scaleAt(const Object* o, u32 depth) {
    i32 scale = o->drawScale ? o->drawScale : o->anim.def->scale;
    return u32(scale << 8) / depth;
}

// Swaps left and right of four corners.
void mirror(Point* corners) {
    std::swap(corners[0], corners[1]);
    std::swap(corners[2], corners[3]);
}

// An upright sprite is drawn by a faster way than one turned by a degree or more.
void place(Face* face, Cel* cel, Point at, i32 roll, u32 scale, bool mirrored) {
    if (std::abs(roll) < Degree) {
        face->flags |= 8;
        face->at = {at.x, at.y, i32(scale)};
        if (mirrored) mirror(reinterpret_cast<Point*>(face->uv));
    } else {
        call(spinSprite, &at, roll, cel, scale);
        if (mirrored) mirror(spareCorners.at);
        call(setCorners, face, &spareCorners);
    }
}

void enlist(Face* face, DrawLayer layer, i32 depth) {
    DrawItem* item = newDrawItem();
    addDrawItem(item, &drawLists + layer, OneFace, depth);
    orZero(item)->face = face;
}

// Which picture shows the object from the side we see. `across` and `along` are the parts of our line of sight that
// lie on two of the object's axes, 0x8000 = all of it.
int celOfView(u32 views, i32 across, i32 along, i32 screenY) {
    switch (views) {
        case 1:
            return 2 - reached(along, {-0x2120, 0x2122});
        case 2:
            return reached((screenY - 0x7a) * 0x12, {-0x1c7, 0x1c7, 0x555});
        case 3:
            return 4 - reached(along, {-0x2ff2, -0xf98, 0xf9a, 0x2ff4});
        case 4: {
            constexpr i32 Limits[] = {-0x163a, 0x163a};
            return (&celOfView9)[(2 - reached(along, Limits)) * 3 + 2 - reached(across, Limits)];
        }
        case 5: {
            constexpr i32 Limits[] = {-0x2bc7, -0x163a, 0x163a, 0x2bc7};
            return (&celOfView25)[(4 - reached(along, Limits)) * 5 + 4 - reached(across, Limits)];
        }
    }
    return 0;
}

}  // namespace

void drawAsSprite(Object* o, Vec* pos) {
    SpriteDef* def = o->anim.def;
    Point screen;
    call(project, pos, &screen);
    findViewMatrix(o);
    Vec sight;
    call(direction, pos, &sight);
    i32 roll = rollOfView();

    const auto& m = viewMatrix.m;
    i32 across = sight.x * m[0][0] + sight.y * m[1][0] + sight.z * m[2][0];
    if (m[2][2] >= 0) across = -across;
    i32 along = -(sight.x * m[0][1] + sight.y * m[1][1] + sight.z * m[2][1]);
    Cel* cel = o->anim.cel + celOfView(def->flags & 7, across >> 15, along >> 15, screen.y);

    u32 scale = scaleAt(o, pos->z);
    Face* face = copyOfPicture(pictureOf(def, cel));
    if (o->flagBytes[3] & 0x40) roll = o->worldAngle.z + cameraAngle.z;
    place(face, cel, screen, roll, scale, o->flags2 & 0x40);
    enlist(face, SpriteLayer, pos->z);
}

// `pos` is a place on the screen; its z only sorts.
void drawAsOverlay(Object* o, Vec* pos) {
    Face* face = copyOfPicture(pictureOf(o->anim.def, o->anim.cel));
    face->flags = 9;
    face->at = {pos->x, pos->y, 0x100};
    enlist(face, OverlayLayer, pos->z);
}

void drawAsDistantSprite(Object* o, Vec* pos) {
    Cel* cel = o->anim.cel;
    const auto* owner = static_cast<DistantBehaviour*>(o->behaviour.get());
    // Halved while it is turned, to stay within 32 bits.
    auto fromCamera = [&](i32 at, i32 camera) { return (at - camera / owner->slowness) >> 1; };
    Vec view{fromCamera(owner->at.x, camera.x), fromCamera(owner->at.y, camera.y), fromCamera(owner->at.z, camera.z)};
    call(rotate, &view, &view, &cameraMatrix);
    view = {view.x << 1, view.y << 1, view.z << 1};
    Point screen;
    call(project, &view, &screen);

    findViewMatrix(o);
    i32 roll = rollOfView();
    u32 scale = scaleAt(o, view.z);
    Face* face = copyOfPicture(pictureOf(o->anim.def, cel));
    place(face, cel, screen, roll, scale, false);
    enlist(face, DistantLayer, pos->z);
}

// The player's ship has 7 x 7 pictures: it is seen from behind, and from the side of the screen it is not on.
void drawShip(Object* o, Vec* pos) {
    SpriteDef* def = o->anim.def;
    Point screen;
    call(project, pos, &screen);
    constexpr i32 Limits[] = {-0x93e, -0x5b0, -0x222, 0x222, 0x5b0, 0x93e};
    int column = reached((screen.x - 0xa0) * Degree / 8 - o->worldAngle.y, Limits);
    int row = reached(o->worldAngle.x + (screen.y - 0x7a) * Degree / 7, Limits);
    Cel* cel = def->cels + (&celOfShip)[row * 7 + column];
    o->anim.cel = cel;
    // There is only one ship, so its picture is used without a copy.
    Face* face = pictureOf(def, cel);
    face->flags = 1;
    place(face, cel, screen, -o->worldAngle.z, 0x100, false);
    enlist(face, SpriteLayer, pos->z);
}

void drawPanorama(Panorama* p) {
    if (p->kind != 1) return;
    auto shift = [](i32 camera, i32 most, i32 range) {
        i32 s = camera * most / range;
        return s < 0 ? std::max(s, -most) : std::min(s, most);
    };
    auto turn = [](i32 angle, i32 pixels) { return angle * pixels / Degree >> 3; };
    i32 x = p->middleX + shift(camera.x, p->shiftX, p->cameraRangeX) + turn(cameraAngle.y, p->perYaw);
    i32 y = p->height / 2 - p->horizon - turn(cameraAngle.x, p->perPitch) +
            shift(camera.y, p->shiftY, p->cameraRangeY);
    y = y < 0 ? 0 : std::min(y, p->height - 1);
    x = x < 0 ? 0 : std::min(x, p->lastX);
    call(drawPicture, p->picture, x, y, backbuffer);
}

// Called with each palette that is loaded; there is nothing to do for it.
void usePalette(u8*) {}

// ---- Waypoints ----

void resetWaypoints() { resetPool(&waypointPool); }

Waypoint* newWaypoint(u32 kind, Vec* pos) {
    auto* w = reinterpret_cast<Waypoint*>(take(&waypointPool, false));
    if (!w) return nullptr;
    w->kind = kind;
    w->pos = *pos;
    return w;
}

bool dropWaypoint(Waypoint* waypoint) {
    unlink(&waypoint->node);
    giveBack(&waypointPool, &waypoint->node);
    return true;
}

}  // namespace fly

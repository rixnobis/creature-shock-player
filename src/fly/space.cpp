// Animations, turned sprites, the stars, the mathematics of space, and the textures of the models.
#include "functions.h"
#include "space.h"

namespace fly {

namespace {

constexpr i32 CentreX = 160, CentreY = 122;  // of the view, on screen
constexpr i32 QuarterTurn = 0x4000;

// Product of two numbers with 15 bits behind the point.
i32 times(i32 a, i32 b) { return a * b >> 15; }

i32 magnitude(i32 v) { return v < 0 ? -v : v; }

template <class T>
Ptr<T> element(Ptr<T> array, i32 i) {
    return Ptr<T>::at(array.a + i * sizeof(T));
}

Ptr<AnimStep> currentStep(const Animation* a) { return element(a->sequence->steps, a->step); }
void showCel(Animation* a) { a->cel = element(a->def->cels, currentStep(a)->cel); }

// Goes one step on; true when that was the last one and the animation starts over.
bool advance(Animation* a) {
    a->step++;
    if (u32(a->step) < a->sequence->count) return false;
    a->step = 0;
    return true;
}

}  // namespace

// ---- animations ----

bool startAnimation(Animation* a) {
    startSequence(a, 0);
    return true;
}

void startSequence(Animation* a, u32 number) {
    if (number >= a->def->sequenceCount) number = 0;
    a->sequence = element(a->def->sequences, number);
    a->step = 0;
    a->timer = currentStep(a)->time;
    showCel(a);
}

bool startModelAnimation(Animation* a) {
    a->sequence = a->model->sequences;
    a->step = 0;
    a->timer = currentStep(a)->time;
    a->meshes = element(a->model->meshes, currentStep(a)->cel);
    a->mesh.a = a->meshes.a;
    return true;
}

// Only sprites are animated this way. Results as for stepAnimation.
i32 stepObjectAnimation(Object* o) { return o->flags & 3 ? -1 : stepAnimation(&o->anim); }

// Returns 1 when the animation has come to its end, -1 when there is none. A step of time 0 stays for good.
i32 stepAnimation(Animation* a) {
    if (!a->def) return -1;
    if (a->timer == 0) return 0;

    bool ended = false;
    if (a->def->flags & 0x40) {  // times are in units of frameTime / 2
        a->timer -= frameTime >> 1;
        while (a->timer < 1) {
            if (advance(a)) ended = true;
            i32 time = currentStep(a)->time;
            if (time == 0) {
                a->timer = 0;
                ended = true;
                break;
            }
            a->timer += time;
        }
    } else {  // times are in frames
        if (--a->timer != 0) return 0;
        ended = advance(a);
        a->timer = currentStep(a)->time;
        if (a->timer == 0) ended = true;
    }
    showCel(a);
    return ended;
}

// ---- sprites ----

// Leaves the four corners of a turned sprite in turnedCorner.
void turnSprite(const Vec* centre, i32 angle, const Cel* cel, i32 scale) {
    const Image* image = cel->face->image;
    if (!image) return;

    ScreenPoint* corners = &turnedCorner;
    i32 left = -image->ax, right = image->w - image->ax;
    i32 top = -image->ay, bottom = image->h - image->ay;
    corners[0] = {left, top};
    corners[1] = {right, top};
    corners[2] = {right, bottom};
    corners[3] = {left, bottom};

    i32 c = cosine(angle) * scale >> 8;
    i32 s = sine(angle) * scale >> 8;
    for (int i = 0; i < 4; i++) {
        auto [x, y] = corners[i];
        corners[i] = {((c * x + s * y) >> 15) + centre->x, ((c * y - s * x) >> 15) + centre->y};
    }
}

// ---- stars ----

void startStars() {
    stars = nullptr;
    resetPool(&starPool);
    starNoise = 0;
    nextStarZ = camera.z;
    starNearest = 0x500;
}

// False when all stars are in use.
bool addStar() {
    Star* star = reinterpret_cast<Star*>(take(&starPool, false));
    if (!star) return false;
    // The range across is not centred: most stars are on the right.
    star->at.x = noise(&starNoise, 0x9000) - 0x2800;
    star->at.y = noise(&starNoise, 0x5000) - 0x2800;
    star->at.z = nextStarZ + 0x4b00;
    star->expires = now + 0x28000;
    link(&stars, &star->node);
    return true;
}

void stepStars() {
    while (nextStarZ <= camera.z && addStar()) nextStarZ += 0x230;

    for (Node *node = stars, *next; node; node = next) {
        next = node->next;
        const Vec at = reinterpret_cast<Star*>(node)->at;
        if (at.z < camera.z + 0x500) {
            unlink(node);
            giveBack(&starPool, node);
            continue;
        }
        i32 distance = at.z - camera.z;
        i32 x = (at.x - camera.x) * 0x100 / distance + CentreX;
        i32 y = (at.y - camera.y) * 0x100 / distance + CentreY;
        if (x >= 0 && x < 320 && y >= 0 && y < 2 * CentreY) call(Fn{0x13845}, x, y, 0xff);
    }
}

// The next of 256 random numbers that are the same in every game, from 0 up to `range`.
u32 noise(u32* position, i32 range) {
    u32 i = *position;
    *position = (i + 1) & 0xff;
    return u32((&noiseTable)[i] * range) >> 12;
}

// ---- angles: 0x10000 is a full turn, sines have 15 bits behind the point ----

i32 cosine(i32 angle) { return sine(angle + QuarterTurn); }

i32 sine(i32 angle) {
    bool negative = angle & 0x8000;
    i32 a = (negative ? ~angle : angle) & 0x7fff;
    if (a & QuarterTurn) a = 0x7fff - a;
    i32 s = sineTable[a / 2];
    return negative ? -s : s;
}

// Known bug: the table's negative angles are read as large positive ones. Just below zero, where the next entry is 0,
// the values in between run backwards through nearly a full turn.
i32 arcSine(i32 value) {
    i32 i = (value + 0x8000) >> 8;
    i32 a = arcSineTable[i], b = arcSineTable[i + 1];
    return a + ((b - a) * (value & 0xff) >> 8);
}

// Angle of the direction (x, y), counted from the x axis: -0x7ff8 to 0x7ff8.
i32 arcTangent(i32 y, i32 x) {
    constexpr i32 Quarter = 0x3ffc;
    auto size = [](i32 v) { return v == INT32_MIN ? INT32_MAX : magnitude(v); };
    auto lookUp = [](i32 small, i32 large) { return i32(arcTangentTable[(small << 15) / large >> 6]); };
    i32 height = size(y), width = size(x);

    i32 angle;
    if (y == 0)
        angle = 0;
    else if (x == 0)
        angle = Quarter;
    else if (height == width)
        angle = Quarter / 2;
    else if (height > width)
        angle = Quarter - lookUp(width, height);
    else
        angle = lookUp(height, width);

    if (x < 0) angle = 2 * Quarter - angle;
    return y < 0 ? -angle : angle;
}

// ---- matrices ----

void setIdentity(Matrix* m) {
    for (int row = 0; row < 3; row++)
        for (int column = 0; column < 3; column++) m->m[row][column] = row == column ? 0x7fff : 0;
}

// Turns by roll about z first, then by pitch about x, then by yaw about y.
void matrixFromAngles(i32 roll, i32 pitch, i32 yaw, Matrix* out) {
    if (!(roll | pitch | yaw)) {
        setIdentity(out);
        return;
    }
    i32 sx = sine(pitch), sy = sine(yaw), sz = sine(roll);
    i32 cx = cosine(pitch), cy = cosine(yaw), cz = cosine(roll);
    auto& m = out->m;
    m[0][0] = times(times(sx, sy), sz) + times(cy, cz);
    m[0][1] = times(times(sx, sy), cz) - times(cy, sz);
    m[0][2] = times(cx, sy);
    m[1][0] = times(cx, sz);
    m[1][1] = times(cx, cz);
    m[1][2] = -sx;
    m[2][0] = times(times(sx, cy), sz) - times(sy, cz);
    m[2][1] = times(times(sx, cy), cz) + times(sy, sz);
    m[2][2] = times(cx, cy);
}

static bool isTurned(const Object* o) { return o->angle.x || o->angle.y || o->angle.z; }

// The object's axes in the world. Kept in the object until its flag for a valid matrix is taken away; an object that is
// not turned against its parent has the parent's.
Matrix* worldMatrix(Object* o) {
    constexpr u8 MatrixValid = 0x20;
    if (o->flagBytes[3] & MatrixValid) return &o->matrix;
    Object* parent = o->parent;
    if (!isTurned(o)) return parent ? worldMatrix(parent) : &identity;

    if (parent) {
        Matrix own;
        matrixFromAngles(o->angle.z, o->angle.x, o->angle.y, &own);
        multiply(worldMatrix(parent), &own, &o->matrix);
    } else
        matrixFromAngles(o->angle.z, o->angle.x, o->angle.y, &o->matrix);
    o->flagBytes[3] |= MatrixValid;
    return &o->matrix;
}

// The object's axes as seen from its parent. This is written over the matrix that worldMatrix keeps.
Matrix* ownMatrix(Object* o) {
    if (!isTurned(o)) return &identity;
    matrixFromAngles(o->angle.z, o->angle.x, o->angle.y, &o->matrix);
    return &o->matrix;
}

void multiply(const Matrix* a, const Matrix* b, Matrix* out) {
    for (int column = 0; column < 3; column++)
        for (int row = 0; row < 3; row++) {
            i32 sum = 0;
            for (int k = 0; k < 3; k++) sum += times(a->m[row][k], b->m[k][column]);
            out->m[row][column] = sum;
        }
}

// From the axes of a model to those of the camera: the view's matrix is turned back, so its columns count as rows.
void setModelToCamera(const Matrix* model, const Matrix* view) {
    for (int column = 0; column < 3; column++)
        for (int row = 0; row < 3; row++) {
            i32 sum = 0;
            for (int k = 0; k < 3; k++) sum += times(model->m[k][column], view->m[k][row]);
            modelToCamera.m[row][column] = sum;
        }
}

// ---- vectors ----

// Out of the axes of `m` into the space around them.
void turn(const Vec* v, Vec* out, const Matrix* m) {
    const auto [x, y, z] = *v;
    auto along = [&](const i32* row) { return (x * (row[0] >> 7) + y * (row[1] >> 7) + z * (row[2] >> 7)) >> 8; };
    *out = {along(m->m[0]), along(m->m[1]), along(m->m[2])};
}

// The same, giving up `shift` bits of the vector rather than seven of the matrix.
void turnShifted(const Vec* v, Vec* out, const Matrix* m, i32 shift) {
    const i32 x = v->x >> shift, y = v->y >> shift, z = v->z >> shift;
    auto along = [&](const i32* row) { return (x * row[0] + y * row[1] + z * row[2]) >> (15 - shift); };
    *out = {along(m->m[0]), along(m->m[1]), along(m->m[2])};
}

// Into the axes of `m`: the opposite of turn().
void turnBack(const Vec* v, Vec* out, const Matrix* m) {
    const auto [x, y, z] = *v;
    auto along = [&](int column) { return (x * m->m[0][column] + y * m->m[1][column] + z * m->m[2][column]) >> 15; };
    *out = {along(0), along(1), along(2)};
}

// Shifts a vector right until each part fits in 15 bits, so that its square fits in 32. Returns by how much.
i32 shrinkTo15Bits(const Vec* v, Vec* out) {
    i32 bits = magnitude(v->x) | magnitude(v->y) | magnitude(v->z);
    i32 shift = 0;
    if (bits > 0x7fff)
        for (shift = 17; bits > 0; bits <<= 1) shift--;
    *out = {v->x >> shift, v->y >> shift, v->z >> shift};
    return shift;
}

// The vector of length 1.0 (0x8000) in the same direction.
void normalize(const Vec* v, Vec* out) {
    shrinkTo15Bits(v, out);
    u32 length = call<u32>(Fn{0x23f22}, out->x * out->x + out->y * out->y + out->z * out->z);
    i32 scale = length ? 0x10000000 / length : 0;
    *out = {out->x * scale >> 13, out->y * scale >> 13, out->z * scale >> 13};
}

// Meant to tell whether `o` looks at the target, `limit` being the cosine of the angle allowed.
// Known bug: the axis is multiplied with the object's place in the world and the target's place taken off after that,
// so the answer depends on where the two are, not on the angle.
bool facesTarget(Object* o, const Object* target, i32 limit) {
    objectMatrix = worldMatrix(o);
    const auto& m = objectMatrix->m;
    return (m[0][2] * o->world.x - target->world.x) + (m[1][2] * o->world.y - target->world.y) +
               (m[2][2] * o->world.z - target->world.z) >
           limit;
}

// Place of an object as the camera sees it, worked out at half size to stay within 32 bits.
void toCamera(const Object* o, Vec* out) {
    Vec half = {(o->world.x - camera.x) >> 1, (o->world.y - camera.y) >> 1, (o->world.z - camera.z) >> 1};
    turnBack(&half, out, &cameraMatrix);
    *out = {out->x << 1, out->y << 1, out->z << 1};
}

// ---- the corners of models ----

static i32 turnUsedVertices(const i16* vertex, ModelPoint* point, const Matrix* m, i32 shift) {
    i32 count = 0;
    for (; point->used >= 0; point++, vertex += 3) {
        if (point->used == 0) continue;
        const i32 x = vertex[0], y = vertex[1], z = vertex[2];
        auto along = [&](const i32* row) { return (x * row[0] + y * row[1] + z * row[2]) >> shift; };
        point->at = {along(m->m[0]), along(m->m[1]), along(m->m[2])};
        count++;
    }
    return count;
}

// Turns the vertices that are in use and returns how many there were.
i32 turnVertices(const i16* vertices, ModelPoint* points, const Matrix* m) {
    return turnUsedVertices(vertices, points, m, 15);
}

// The same for a model stored at a sixteenth of its size.
i32 turnSmallVertices(const i16* vertices, ModelPoint* points, const Matrix* m) {
    return turnUsedVertices(vertices, points, m, 11);
}

void projectPoint(const Vec* v, ScreenPoint* out) {
    if (v->z < 1)
        *out = {0x40000000, 0x40000000};
    else
        *out = {v->x * 0x100 / v->z + CentreX, v->y * 0x100 / v->z + CentreY};
}

// What is further out than four times its distance is put at a fixed place outside the picture.
static i32 projectLimited(i32 v, i32 z, i32 centre) {
    constexpr i32 Outside = 0x400;
    const i32 limit = z * 0x400 / 0x100;
    if (v > 0 && v > limit) return Outside;
    if (v <= 0 && -v > limit) return -Outside;
    return v * 0x100 / z + centre;
}

static void projectVertex(const Vec& point, const Vec& offset, ScreenVertex* out) {
    const i32 z = point.z + offset.z;
    if (z < 1) {
        out->state = ScreenVertex::Behind;
        return;
    }
    out->state = ScreenVertex::Visible;
    out->x = projectLimited(point.x + offset.x, z, CentreX);
    out->y = projectLimited(point.y + offset.y, z, CentreY);
}

void projectUsedPoints(const ModelPoint* points, const Vec* offset, ScreenVertex* out) {
    for (; points->used >= 0; points++, out++) {
        if (points->used)
            projectVertex(points->at, *offset, out);
        else
            out->state = ScreenVertex::Unused;
    }
}

void projectPoints(const Vec* points, const Vec* offset, ScreenVertex* out, i32 count) {
    for (i32 i = 0; i != count; i++) projectVertex(points[i], *offset, &out[i]);
}

// ---- the textures of the models ----

static u32 textureCount(const ModelDef* model) { return model->unknown20; }

static void selectTextureFile() { textureFile = &(&textureFiles)[textureStage]; }

// Loads the picture with the textures of this mission, unless it is there already, and cuts it into sheets.
static void loadTextureSheets() {
    selectTextureFile();
    if (textureFile->flagBytes[1] & 0x80) return;
    call(Fn{0x243c3}, textureFile.get());
    textureImage = textureCel.face->image;
    for (i32 i = 0; i < SheetCount; i++) {
        Image& sheet = (&textureSheets)[i];
        sheet = *textureImage;
        sheet.pixels.a += i * SheetLines * 256;
    }
}

// Gives each texture its sheet. Until then its lines count from the top of the whole picture.
static void placeTextures(Ptr<TextureSet> sets, u32 count) {
    for (u32 i = 0; i < count; i++)
        for (auto& level : element(sets, i)->level) {
            Face* face = level.face;
            if (!u8(level.used)) {
                level.face = nullptr;
            } else if (face && !face->image) {
                i32 sheet = face->uv[1] >> 8;
                face->image = &(&textureSheets)[sheet];
                for (int corner = 0; corner < 4; corner++) face->uv[2 * corner + 1] -= sheet * SheetLines;
            }
        }
}

constexpr u8 ModelLoaded = 0x80;  // in byte 1 of a model's flags
constexpr u32 CanyonLoaded = 1;

// The result of the two that load is always false.
bool loadModelTextures(ModelDef* model) {
    if (model->flagBytes[1] & ModelLoaded) return false;
    loadTextureSheets();
    placeTextures(model->textures, textureCount(model));
    model->flagBytes[1] |= ModelLoaded;
    call(Fn{0x2b49e}, model);
    return false;
}

bool loadCanyonTextures(CanyonTextures* canyon) {
    if (canyon->flags & CanyonLoaded) return false;
    loadTextureSheets();
    placeTextures(canyon->textures, canyon->textureCount);
    call(Fn{0x2b4d8});
    canyon->flags |= CanyonLoaded;
    return false;
}

bool dropModelTextures(ModelDef* model) {
    if (!(model->flagBytes[1] & ModelLoaded)) return true;
    // The sparks are in both missions: they get their sheets anew from the next mission's picture.
    if (model == &sparkModel)
        for (u32 i = 0; i < textureCount(model); i++)
            if (Face* face = element(model->textures, i)->level[0].face) face->image = nullptr;
    selectTextureFile();
    call(Fn{0x2466c}, textureFile.get());
    model->flagBytes[1] &= ~ModelLoaded;
    return true;
}

bool dropCanyonTextures(CanyonTextures* canyon) {
    if (!(canyon->flags & CanyonLoaded)) return true;
    selectTextureFile();
    call(Fn{0x2466c}, textureFile.get());
    canyon->flags &= ~CanyonLoaded;
    return true;
}

}  // namespace fly

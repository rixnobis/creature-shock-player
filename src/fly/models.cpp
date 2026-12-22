// 3D models: preparing them once they are in memory, turning them into faces, and the order the faces are drawn in.
#include "models.h"

#include <algorithm>

namespace fly {

namespace {

constexpr u32 ScreenVertices = 0xdf0dc, ViewVertices = 0xd3b30;

const Fn makeFace{0x40180}, setCorners{0x40096}, addFace{0x40225};
const Fn scratch{0x1a0f4};
const Fn matrixOf{0x2816d}, setViewMatrix{0x28723}, rotate{0x295a8};
const Fn turnWanted{0x29920}, turnWantedFine{0x2981e};
const Fn projectWanted{0x29b42}, projectAll{0x29ce3};

template <class F>
void forEachMesh(ModelDef* def, F f) {
    for (u32 i = 0; i < def->meshCount; i++)
        for (Mesh& mesh : def->meshes[i].detail) f(mesh);
}

template <class F>
void forEachQuad(ModelDef* def, F f) {
    forEachMesh(def, [&](Mesh& mesh) {
        for (i32 i = 0; i < mesh.quadCount; i++) f(mesh.quads[i]);
    });
}

}  // namespace

// ---- Preparing: numbers in the data become pointers ----

void linkScreenCorners(ModelDef* def, Mesh* mesh) {
    if (def->flags & 0x40) return;
    for (i32 i = 0; i < mesh->quadCount; i++)
        for (auto& corner : mesh->quads[i].screen) corner.a = ScreenVertices + corner.a * sizeof(Vec);
}

void linkViewCorners(ModelDef* def, Mesh* mesh) {
    u32 size = def->flags & 0x10 ? sizeof(ViewPoint) : sizeof(Vec);
    for (i32 i = 0; i < mesh->quadCount; i++) {
        Quad& quad = mesh->quads[i];
        for (int c = 0; c < 4; c++) {
            i32 vertex = i32(quad.screen[c].a - ScreenVertices) / i32(sizeof(Vec));
            quad.view[c].a = ViewVertices + vertex * size;
        }
    }
}

void linkCorners(ModelDef* def) {
    forEachMesh(def, [&](Mesh& mesh) {
        linkScreenCorners(def, &mesh);
        linkViewCorners(def, &mesh);
    });
    def->flags |= 0x60;
    if (!(def->flags & 0x10)) def->flags &= ~0x20;
}

void chooseQuadDrawers(ModelDef* def) {
    if (def->flags & 0x80) return;
    forEachQuad(def, [&](Quad& quad) {
        // Only some textures of the canyon follow the texture detail.
        bool byDetail = def->flags & 0x4000 && quad.texture->level[0].face->flags & 0x40;
        int detail = byDetail ? textureDetail : 0;
        quad.draw = (&quadDrawers)[detail * QuadDrawerCount + i32(quad.flags & 0xf)];
    });
    def->flags |= 0x80;
}

void setTextureDetail(i16 detail) {
    textureDetail = detail;
    for (int i = 0; i < CanyonModelCount; i++) {
        ModelDef* def = (&canyonModels2)[i];
        def->flags &= ~0x80;
        chooseQuadDrawers(def);
    }
}

void linkTextures(ModelDef* def) {
    if (def->flags & 0x100 || !def->textures) return;
    forEachQuad(def, [&](Quad& quad) { quad.texture.a = def->textures.a + quad.texture.a * sizeof(TextureSet); });
    def->flags |= 0x100;
}

void linkHitShape(ModelDef* def) {
    if (def->flags & 0x200) return;
    i32 shape = i32(def->hitShape.a);
    def->hitShape = shape < 0 ? nullptr : &boundShapes + shape;
    def->flags |= 0x200;
}

void prepareModel(ModelDef* def) {
    linkCorners(def);
    linkTextures(def);
    chooseQuadDrawers(def);
    linkHitShape(def);
}

void prepareModels() {
    for (int i = 0; i < CanyonModelCount; i++) {
        ModelDef* def = (&canyonModels)[i];
        def->flags |= 0x4000;
        prepareModel(def);
    }
    for (int i = 0; i < OtherModelCount; i++) prepareModel((&otherModels)[i]);
}

void preparePlanes() {
    if (planesPrepared) return;
    planesPrepared = 1;
    for (int i = 0; i < BoundShapeCount; i++) {
        BoundShape& shape = (&boundShapes)[i];
        if (!shape.model) continue;
        Quad* quads = shape.model->meshes->detail[0].quads;
        for (BoundPlane* plane = shape.planes; plane->kind; plane++) {
            const Quad& quad = quads[plane->quad];
            plane->normal = quad.normal;
            plane->d = quad.d;
        }
    }
}

// A copy with its own vertices (of the best detail level only), for models that change their shape.
ModelDef* copyModel(ModelDef* def) {
    // More than the description's 0x34 bytes: the game copies what follows it as well.
    constexpr u32 DefBytes = 0x4c;
    auto* copy = callStack<ModelDef*>(scratch, DefBytes);
    if (!copy) return nullptr;
    memcpy(static_cast<void*>(copy), def, DefBytes);
    copy->flags |= 4;

    u32 meshBytes = def->meshCount * sizeof(MeshSet);
    copy->meshes = callStack<MeshSet*>(scratch, meshBytes);
    if (!copy->meshes) {
        dropModelCopy(copy);
        return nullptr;
    }
    if (def->meshes) memcpy(static_cast<void*>(copy->meshes.get()), def->meshes, meshBytes);

    for (u32 i = 0; i < def->meshCount; i++) copy->meshes[i].detail[0].vertices = nullptr;
    for (u32 i = 0; i < def->meshCount; i++) {
        const Mesh& from = def->meshes[i].detail[0];
        Mesh& to = copy->meshes[i].detail[0];
        u32 bytes = from.vertexCount * 3 * sizeof(i16);
        to.vertices = callStack<i16*>(scratch, bytes);
        if (!to.vertices) {
            dropModelCopy(copy);
            return nullptr;
        }
        if (from.vertices) memcpy(to.vertices, from.vertices, bytes);
    }
    return copy;
}

// The scratch memory itself is given back all at once elsewhere.
void dropModelCopy(ModelDef* def) {
    if (!def || !(def->flags & 4) || !def->meshes) return;
    for (u32 i = 0; i < def->meshCount; i++) def->meshes[i].detail[0].vertices = nullptr;
    def->meshes = nullptr;
}

// ---- Corners ----

void projectFrom(Vec* point, Vec* eye, Point* screen) {
    i32 depth = point->z - eye->z;
    screen->x = (point->x - eye->x) * 0x100 / depth + 0xa0;
    screen->y = (point->y - eye->y) * 0x100 / depth + 0x7a;
}

void turnWantedVertices(Object* o) {
    Mesh* mesh = o->anim.mesh;
    if (mesh->shift == 0)
        turnedVertexCount = call<i32>(turnWanted, mesh->vertices, &viewPoints, &viewMatrix);
    else if (mesh->shift == 4)
        turnedVertexCount = call<i32>(turnWantedFine, mesh->vertices, &viewPoints, &viewMatrix, 4);
}

void turnAllVertices(Object* o) {
    Mesh* mesh = o->anim.mesh;
    int shift = (15 - mesh->shift) & 31;
    const i16* v = mesh->vertices;
    const auto& m = viewMatrix.m;
    for (i32 i = 0; i < modelVertexCount; i++, v += 3) {
        auto turned = [&](const i32* row) { return (v[0] * row[0] + v[1] * row[1] + v[2] * row[2]) >> shift; };
        (&viewVertices)[i] = {turned(m[0]), turned(m[1]), turned(m[2])};
    }
}

void clearWanted(u32 vertexCount, u32 quadCount) {
    for (u32 i = 0; i < vertexCount; i++) (&viewPoints)[i].wanted = 0;
    (&viewPoints)[vertexCount].wanted = -1;
    for (u32 i = 0; i < quadCount; i++) (&quadFacing)[i] = 0;
    facingQuadCount = 0;
    turnedVertexCount = 0;
}

// ---- Draw lists ----

void startDrawLists() {
    faceNodeCount = 0;
    drawItemCount = 0;
    bucketSetCount = 0;
    for (int i = 0; i <= OverlayLayer; i++) (&drawLists)[i] = {nullptr, nullptr};
}

void clearBuckets(Ptr<FaceNode>* buckets) {
    std::fill_n(orZero(buckets), BucketCount, nullptr);
}

DrawItem* newDrawItem() { return drawItemCount < MaxDrawItems ? &drawItems + drawItemCount++ : nullptr; }

namespace {
FaceNode* newFaceNode() {
    return orZero(faceNodeCount < MaxFaceNodes ? &faceNodes + faceNodeCount++ : nullptr);
}
}  // namespace

void addDrawItem(DrawItem* item, DrawList* list, u32 kind, i32 depth) {
    if (list->first)
        list->last->next = item;
    else
        list->first = item;
    list->last = item;
    item = orZero(item);
    item->next = nullptr;
    item->kind = kind;
    item->depth = depth;
}

// ---- Models ----

namespace {

// Brightness 0..31 at a distance; `full` is what everything nearer than the range gets.
i32 brightnessAt(i32 depth, i32 full) {
    const LightRange& range = *lightRange;
    if (depth <= range.nearest) return full;
    if (depth >= range.farthest) return 0;
    return 0x1f - ((depth - range.nearest) >> (range.shift & 31));
}

DrawList* layerOfModel() { return &drawLists + (drawnModel->flags & 3); }

// Marks the quads that face the camera, and their corners.
void cullQuads(const Mesh& mesh, const Vec& pos) {
    Vec eye{-pos.x, -pos.y, -pos.z};
    call(rotate, &eye, &eye, &viewMatrix);
    clearWanted(mesh.vertexCount, mesh.quadCount);
    for (u32 i = 0; i < u32(mesh.quadCount); i++) {
        const Quad& quad = mesh.quads[i];
        i32 side = quad.normal.x * eye.x + quad.normal.y * eye.y + quad.normal.z * eye.z;
        if (side < -(quad.d + 0x3fff)) continue;
        (&quadFacing)[i] = 1;
        for (auto corner : quad.view) at<ViewPoint>(corner.a).wanted = 1;
        facingQuadCount++;
    }
}

enum FaceTest : u32 { ByWinding, ByMark, Always };

// Whether the corners a, b, c run around the front of a face on screen.
bool facesUs(const Vec& a, const Vec& b, const Vec& c) {
    return (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y) >= 0;
}

bool facesUs(const Quad& quad) {
    const auto& s = quad.screen;
    if (facesUs(*s[0], *s[1], *s[2])) return true;
    return !(quad.flags & 0x10) && facesUs(*s[2], *s[3], *s[0]);
}

// Depth of the farthest corner.
i32 depthOf(const Quad& quad) {
    return std::max({quad.view[0]->z, quad.view[1]->z, quad.view[2]->z, quad.view[3]->z});
}

bool inFront(const Quad& quad) {
    return std::all_of(quad.screen, quad.screen + 4, [](const Ptr<Vec>& corner) { return corner->z == 4; });
}

// The face of a quad, or nothing when part of it is behind the camera.
Face* faceOf(Quad& quad, i32 depth) {
    if (!inFront(quad)) return nullptr;
    return call<Face*>(quad.draw, &quad, depth);
}

}  // namespace

void drawAsModel(Object* o, Vec* pos) {
    Ptr<LightRange> before = lightRange;
    ModelDef* def = o->anim.model;
    drawnModel = def;
    modelDepth = pos->z;
    bucketDepth = u32(def->radius) >> 3;
    modelVariant = o->flags2 & 0x1f;
    if (u32 range = (def->flags & 0x1c00) >> 10) lightRange = &lightRanges + (range - 1);
    if (def->flags & 0x2000) modelBrightness = brightnessAt(pos->z, 0x1f);

    objectMatrix = call<Matrix*>(matrixOf, o);
    call(setViewMatrix, objectMatrix, &cameraMatrix);
    call(rotate, &sunDirection, &modelSun, objectMatrix);

    const Mesh& mesh = *o->anim.mesh;
    bool culled = def->flags & 0x10;
    if (culled) cullQuads(mesh, *pos);
    modelVertexCount = mesh.vertexCount;
    modelQuadCount = mesh.quadCount;
    if (culled) {
        turnWantedVertices(o);
        call(projectWanted, &viewPoints, pos, &screenVertices);
    } else {
        turnAllVertices(o);
        call(projectAll, &viewVertices, pos, &screenVertices, mesh.vertexCount);
    }
    modelUnknown14 = def->unknown14;
    modelMarked = (o->flags & 0x400000) != 0;

    switch (o->flags & 0x180000) {
        case 0:
            sortFaces(pos->z, mesh.quads, mesh.quadCount, culled);
            break;
        case 0x100000:
            listFaces(pos->z, mesh.quads, mesh.quadCount, culled ? ByMark : def->flags & 8 ? Always : ByWinding);
            break;
    }
    lightRange = before;
}

// The faces in the order of the model's data.
void listFaces(i32 depth, Quad* quads, i32 count, u32 test) {
    Ptr<FaceNode> first;
    Ptr<FaceNode>* end = &first;
    for (i32 i = 0; test <= Always && i != count; i++) {
        Quad& quad = quads[i];
        if (test == ByWinding && !facesUs(quad)) continue;
        if (test == ByMark && !(&quadFacing)[i]) continue;
        i32 faceDepth = depth + depthOf(quad);
        Face* face = faceOf(quad, faceDepth);
        if (!face) continue;
        FaceNode* node = newFaceNode();
        *end = node;
        end = &node->next;
        node->face = face;
        node->depth = faceDepth;
    }
    *end = nullptr;

    DrawItem* item = newDrawItem();
    addDrawItem(item, layerOfModel(), ListedFaces, depth);
    orZero(item)->faces = first;
}

// The faces from the farthest to the nearest.
void sortFaces(i32 depth, Quad* quads, i32 count, bool culled) {
    Ptr<FaceNode>* buckets = bucketSetCount < MaxDrawItems ? &bucketStore + bucketSetCount++ * BucketCount : nullptr;
    clearBuckets(buckets);
    for (i32 i = 0; i != count; i++) {
        Quad& quad = quads[i];
        if (culled ? !(&quadFacing)[i] : quad.flags & 0x20 || !facesUs(quad)) continue;
        i32 ownDepth = depthOf(quad);
        if (Face* face = faceOf(quad, depth + ownDepth)) insertFace(face, ownDepth, depth, buckets);
    }
    DrawItem* item = newDrawItem();
    addDrawItem(item, layerOfModel(), SortedFaces, depth);
    orZero(item)->buckets = buckets;
}

// `depth` is counted from the middle of the model; each bucket holds an eighth of its size.
void insertFace(Face* face, i32 depth, i32 modelDepth, Ptr<FaceNode>* buckets) {
    i32 step = bucketDepth;
    int bucket;
    if (depth >= 0)
        bucket = depth < step ? 3 : depth < step * 2 ? 2 : depth < step * 3 ? 1 : 0;
    else
        bucket = -depth <= step ? 4 : -depth <= step * 2 ? 5 : -depth <= step * 3 ? 6 : 7;
    depth += modelDepth;

    FaceNode* node = newFaceNode();
    Ptr<FaceNode>* link = orZero(buckets) + bucket;
    while (*link && depth < (*link)->depth) link = &(*link)->next;
    node->next = *link;
    *link = node;
    node->face = face;
    node->depth = depth;
}

namespace {

// Calls f for every face of an item, farthest first.
template <class F>
void forEachFace(DrawItem* item, F f) {
    auto walk = [&](FaceNode* node) {
        for (; node; node = node->next) f(node->face, node->depth);
    };
    if (item->kind == OneFace) f(item->face, item->depth);
    if (item->kind == SortedFaces)
        for (int i = 0; i < BucketCount; i++) walk(item->buckets[i]);
    if (item->kind == ListedFaces) walk(item->faces);
}

void drawAll(DrawItem* item) {
    for (; item; item = item->next) drawItem(item);
}

}  // namespace

void drawItem(DrawItem* item) {
    forEachFace(item, [](Face* face, i32) { call(addFace, face); });
}

void drawFrame() {
    drawAll((&drawLists)[DistantLayer].first);
    // Sprites go in between the faces of the models.
    DrawItem* sprite = (&drawLists)[SpriteLayer].first;
    for (DrawItem* item = (&drawLists)[ModelLayer].first; item; item = item->next)
        forEachFace(item, [&](Face* face, i32 depth) {
            for (; sprite && depth < sprite->depth; sprite = sprite->next) drawItem(sprite);
            call(addFace, face);
        });
    drawAll(sprite);
    drawAll((&drawLists)[OverlayLayer].first);
}

// ---- Light ----

void completeLightRange(LightRange* range) {
    i32 length = range->farthest - range->nearest;
    range->textureFar = range->farthest - length / 8;
    range->textureNear = range->nearest * 6 / 8;
    range->unknown14 = 10;
    range->shift = 0;
    for (i32 step = length >> 5; step > 1; step >>= 1) range->shift++;
}

void startLight(i32 range) {
    for (int i = 0; i < LightRangeCount; i++) completeLightRange(&lightRanges + i);
    lightRange = &lightRanges + range;
}

// ---- The ways to draw a quad ----

namespace {

enum FaceFlags : u32 { Flat = 2, TexturedOrFlat = 4 };

// The light a quad gets from the sun, less with distance: 0..31.
i32 shadeOf(const Quad& quad, i32 depth) {
    const Vec& n = quad.normal;
    i32 toSun = -((modelSun.x * n.x + modelSun.y * n.y + modelSun.z * n.z) >> 15);
    i32 light = toSun < 0 ? 4 : (toSun * 27 >> 15) + 4;
    return brightnessAt(depth, 0x20) * light >> 5;
}

// Palette index of a 5:5:5 colour at brightness 0..31.
u32 shaded(u32 colour, i32 brightness) {
    auto channel = [&](u32 mask) { return (colour & mask) * u32(brightness + 1) >> 5 & mask; };
    return paletteOfColour[channel(0x7c00) | channel(0x3e0) | channel(0x1f)];
}

// A face with a texture, or without one a flat face. The colour is in byte 1 of the flags.
void dress(Face* face, const Face* texture, u32 colour) {
    if (texture) {
        memcpy(face->uv, texture->uv, sizeof(face->uv));
        face->image = texture->image;
        face->flags = texture->flags | TexturedOrFlat;
    } else {
        face->image = nullptr;
        face->flags = Flat;
    }
    face->flags |= colour << 8;
}

void placeCorners(Face* face, const Quad& quad) {
    for (int i = 0; i < 4; i++) spareCorners.at[i] = {quad.screen[i]->x, quad.screen[i]->y};
    call(setCorners, face, &spareCorners);
}

Face* litTextured(Quad* quad, i32 depth, i32 textureLimit) {
    i32 shade = shadeOf(*quad, depth);
    Face* face = call<Face*>(makeFace);
    Face* texture = nullptr;
    if (shade >= 8 && depth < textureLimit) texture = quad->texture->level[(&textureOfShade)[shade]].face;
    dress(face, texture, shaded(quad->colour, shade));
    placeCorners(face, *quad);
    return face;
}

Face* flat(Quad* quad, u32 colour) {
    Face* face = call<Face*>(makeFace);
    dress(face, nullptr, colour);
    placeCorners(face, *quad);
    return face;
}

}  // namespace

Face* drawPlainQuad(Quad* quad, i32) { return flat(quad, paletteOfColour[quad->colour]); }

Face* drawTexturedQuad(Quad* quad, i32) {
    Face* face = call<Face*>(makeFace);
    dress(face, quad->texture->level[0].face, quad->colour);
    placeCorners(face, *quad);
    return face;
}

Face* drawLitQuad(Quad* quad, i32 depth) { return flat(quad, shaded(quad->colour, shadeOf(*quad, depth))); }

Face* drawLitTexturedQuad(Quad* quad, i32 depth) { return litTextured(quad, depth, lightRange->textureFar); }

Face* drawLitTexturedQuadNear(Quad* quad, i32 depth) { return litTextured(quad, depth, lightRange->textureNear); }

Face* drawFadingQuad(Quad* quad, i32 depth) { return flat(quad, shaded(quad->colour, brightnessAt(depth, 0x1f))); }

}  // namespace fly

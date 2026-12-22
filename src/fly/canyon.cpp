// The canyon of the second mission: a net of pieces that branches and joins again, each with a model of its walls and
// a list of what waits in it.
#include "pilot.h"
#include "stage.h"

#include <algorithm>
#include <span>

namespace fly {
namespace {

FLY_VAR(Track, firstPiece, 0x8a1ae);
constexpr i32 PieceCount = 465;
std::span<Track> allPieces() { return {&firstPiece, PieceCount}; }

enum PieceFlags : u8 { HasSpawns = 0x10, SpawnsStarted = 0x20 };

FLY_VAR(SpawnKind, spawnKinds, 0x79ba4);

// The pieces in view get their objects anew every frame.
constexpr u32 ShownMax = 10;
constexpr i32 ShownDepth = 4;  // this many pieces ahead
FLY_VAR(Object, shownPieces, 0x10c998);
FLY_VAR(u32, shownCount, 0x10d078);
constexpr u32 PieceObjectFlags = 0x900002;

constexpr Fn DrawModel = address::drawAsModel, StepScenery = address::stepObstacle;
constexpr u32 PieceName = 0x717d0, SpawnName = 0x717d8;

// How close to the walls the ship may come.
constexpr i32 SideRoom = 640, HeightRoom = 256;
constexpr i32 NearestReach = 32000;

ModelDef* modelOf(const Track* piece) { return reinterpret_cast<ModelDef*>(piece->shape.get()); }

Behaviour* spawnScenery(Track* piece, Spawn* spawn, Ptr<Node>& list) {
    const SpawnKind& kind = (&spawnKinds)[spawn->kind];
    Vec place{piece->pos.x + spawn->x, piece->pos.y + spawn->y, piece->pos.z + spawn->z};
    Object* object = makeFixture(kind.flags & 2, &place, &spawn->angle, kind.def);
    link(&list, &object->node);

    Behaviour* behaviour = newBehaviour(StepScenery, u32(sizeof(Behaviour)), 0);
    memcpy(behaviour->name, mem + SpawnName, 7);
    behaviour->object = object;
    object->behaviour = behaviour;
    object->flags |= 0x5000;
    link(&behaviours, &behaviour->node);
    return behaviour;
}

}  // namespace

bool loadBackdrop(Backdrop* backdrop) {
    Backdrop& b = *backdrop;
    if (!b.picture.pixels) {
        loadPicture(&b.picture, b.file);
        b.width = b.picture.w;
        b.height = b.picture.h;
        if (!b.picture.pixels) {
            b.ready = 0;
            return false;
        }
    }
    b.shownWidth = 320 + 2 * b.margin;
    b.shownHeight = b.height;
    b.smallestX = 0;
    b.largestX = b.width - 320 - b.margin;
    b.offsetX = -160 - b.margin;
    b.offsetY = -b.height / 2;
    b.centre = 160;
    b.middleX = b.width / 2 + b.offsetX;
    b.shiftX = b.middleX - b.margin;
    b.ready = 1;
    return true;
}

// ---- The pieces in view ----

void resetCanyonObjects() {
    Object* before = nullptr;
    for (Object& o : std::span(&shownPieces, ShownMax)) {
        memcpy(o.name, mem + PieceName, sizeof o.name);
        o.flags = PieceObjectFlags;
        o.draw = DrawModel;
        o.worldAngle = o.angle = {0, 0, 0};
        o.node.next = &(&o + 1)->node;
        o.node.prev = reinterpret_cast<Node*>(before);
        before = &o;
    }
    shownCount = 0;
}

// Shows a piece and those that follow it, on both branches.
void showPiecesFrom(Track* piece, i32 depth) {
    if (depth <= 0 || !piece) return;
    // When they run out, the original writes this one to address 0.
    if (shownCount < ShownMax) {
        Object& o = (&shownPieces)[shownCount++];
        ModelDef* model = modelOf(piece);
        o.node.next = &(&o + 1)->node;
        o.world = piece->pos;
        o.radius = o.size = model->radius;
        o.flags = PieceObjectFlags;
        o.anim.model = model;
        o.anim.mesh.a = model->meshes.a;
    }
    Track* left = static_cast<Track*>(piece->next[0].get());
    Track* right = static_cast<Track*>(piece->next[1].get());
    if (left) showPiecesFrom(left, depth - 1);
    if (right && right != left) showPiecesFrom(right, depth - 1);
    if ((piece->flagBytes[0] & HasSpawns) && !(piece->flagBytes[0] & SpawnsStarted)) startSpawns(piece);
}

void showCanyon(Track* piece) {
    shownCount = 0;
    showPiecesFrom(piece, ShownDepth);
    if (shownCount) {
        canyonObjects = &shownPieces;
        (&shownPieces)[shownCount - 1].node.next = nullptr;
    } else
        canyonObjects = nullptr;
}

// ---- Where something is ----

// Moves on to the next piece or back to the one before when a position has left this one. At a fork the side it is on
// decides.
bool followPiece(Ptr<Track>* piece, const Vec* at) {
    Track* here = *piece;
    if (!here) return false;
    const Ptr<Track>* ways;
    if (at->z > here->pos.z + here->shape->to)
        ways = here->next;
    else if (at->z < here->pos.z + here->shape->from)
        ways = here->before;
    else
        return false;
    i32 side = at->x > here->pos.x;
    piece->a = ways[side].a ? ways[side].a : ways[!side].a;
    return true;
}

Track* nearestPiece(Track*, const Vec* at, bool) {
    Track* nearest = nullptr;
    i32 shortest = 0x7fffffff;
    for (Track& piece : allPieces()) {
        i32 x = piece.pos.x - at->x, y = piece.pos.y - at->y, z = piece.pos.z - at->z;
        if ((z < 0 ? -z : z) >= NearestReach) continue;
        i32 distance = squareRoot(x * x + y * y + z * z);
        if (distance < shortest) {
            nearest = &piece;
            shortest = distance;
        }
    }
    return nearest;
}

// Puts ship and camera into a piece of the canyon: `where` is that piece, or a position near it.
void enterCanyon(void* where, bool isPiece, Object* ship, Object* camera) {
    Player* pilot = static_cast<Player*>(ship->behaviour.get());
    Camera* follower = static_cast<Camera*>(camera->behaviour.get());
    Track* piece = isPiece ? static_cast<Track*>(where)
                                 : nearestPiece(canyonStart, static_cast<const Vec*>(where), true);
    const Vec place = piece->pos;
    pilot->track = piece;
    camera->world = camera->pos = place;
    ship->world = ship->pos = place;
    pilot->trackFlags = Player::NewTrack;
    follower->track = piece;
    follower->middle = follower->nextMiddle = place;

    const TrackShape& shape = *piece->shape;
    scenery->view->halfWidth = std::min(-shape.left, shape.right) - SideRoom;
    scenery->view->halfHeight = std::min(-shape.top, shape.bottom) - HeightRoom;
}

// ---- What waits in the canyon ----

void startSpawns(Track* piece) {
    for (Spawn& spawn : std::span(piece->spawns.get(), piece->spawnCount)) {
        Fn start = (&spawnKinds)[spawn.kind].start;
        if (start) call(start, piece, &spawn);
    }
    piece->flagBytes[0] |= SpawnsStarted;
}

void resetSpawns() {
    for (Track& piece : allPieces()) piece.flagBytes[0] &= ~SpawnsStarted;
}

Spawn* findSpawn(Track* piece, i32 kind) {
    for (Spawn& spawn : std::span(piece->spawns.get(), piece->spawnCount))
        if (spawn.kind == kind) return &spawn;
    return nullptr;
}

// Scenery that only stands there. No kind in the table uses these two.
Behaviour* spawnNear(Track* piece, Spawn* spawn) { return spawnScenery(piece, spawn, objects); }
Behaviour* spawnFar(Track* piece, Spawn* spawn) { return spawnScenery(piece, spawn, farObjects); }

}  // namespace fly

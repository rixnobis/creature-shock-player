// Flies the ship instead of a person. For tests: it goes after what can be shot, gets out of the way of what comes
// close, and takes the branches of the canyon that lead to its end.
#include "autopilot.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <vector>

#include "hits.h"
#include "pilot.h"

namespace fly {

namespace {

constexpr u32 LastTrack = 0x8a8bc;
constexpr int Enemies = 1;  // their list of colliders

// Whether the end of the canyon can be reached from here.
bool leadsOut(const Track* t, std::map<const Track*, bool>& known) {
    if (!t) return false;
    if (addressOf(t) == LastTrack) return true;
    auto [i, fresh] = known.try_emplace(t, false);
    if (!fresh) return i->second;
    bool out = leadsOut(t->next[0], known) || leadsOut(t->next[1], known);
    return known[t] = out;
}

struct Aim {
    i32 x, y;
    bool fire;
};

Aim courseInSpace(const Vec& at) {
    const View& view = *scenery->view;
    Aim c{at.x, at.y, false};
    i32 best = 1 << 30, awayX = 0, awayY = 0;
    for (Ptr<Node> n = (&colliderLists)[Enemies]; n; n = n->next) {
        const Collider& k = *reinterpret_cast<Collider*>(n.get());
        if (!k.object) continue;
        const Vec& w = k.object->world;
        i32 dx = w.x - at.x, dy = w.y - at.y, dz = w.z - at.z;
        if (dz < -500 || dz > 60000) continue;
        i32 across = std::abs(dx) + std::abs(dy);
        if (dz < 5000 && std::max(std::abs(dx), std::abs(dy)) < k.radius + 900) {
            awayX += dx > 0 ? -1 : 1;
            awayY += dy > 0 ? -1 : 1;
        }
        if (!(k.flags & TakesDamage) || dz < 3500) continue;
        if (std::abs(w.x) > view.halfWidth + 500 || std::abs(w.y) > view.halfHeight + 500) continue;
        if (i32 cost = dz + across * 2; cost < best) {
            best = cost;
            c = {w.x, w.y, true};
        }
    }
    if (awayX || awayY) {
        c.x = at.x + awayX * 2000;
        c.y = at.y + awayY * 2000;
        if (at.x > view.halfWidth - 600) c.x = at.x - 2000;
        if (at.x < 600 - view.halfWidth) c.x = at.x + 2000;
    }
    return c;
}

Aim courseInCanyon(const Vec& at) {
    std::map<const Track*, bool> known;
    const Track* t = static_cast<Player*>(player.get())->track;
    if (!t) return {at.x, at.y, false};
    const Track* next = leadsOut(t->next[0], known) ? t->next[0] : t->next[1];
    if (!next) next = t->next[0];
    const bool atFork = (t->flags & 3) == 1;
    Vec goal = t->pos;
    if (next && (atFork || at.z > t->pos.z - 2000)) goal = next->pos;
    if (next && (next->flags & 3) == 1) goal.x += (leadsOut(next->next[0], known) ? -1 : 1) * 2500;
    // Something stands in the way: around it, first on one side, then on the other.
    static i32 farthest, waited, around, tries, side = 1;
    if (at.z > farthest + 200 || at.z < farthest - 20000) {
        if (at.z > farthest + 280) tries = 0;
        farthest = at.z;
        waited = 0;
    } else if (around <= 0 && ++waited > 15) {
        waited = 0;
        around = 30 * ++tries;  // further out each time
        side = -side;
    }
    if (--around > 0 && !atFork) return {at.x + side * 2000, goal.y, true};
    Aim c{goal.x, goal.y, true};
    if (atFork) return c;
    for (Ptr<Node> n = (&colliderLists)[Enemies]; n; n = n->next) {
        const Collider& k = *reinterpret_cast<Collider*>(n.get());
        if (!k.object) continue;
        i32 dx = k.object->world.x - at.x, dy = k.object->world.y - at.y, dz = k.object->world.z - at.z;
        if (dz < 0 || dz > 5000 || std::abs(dx) > k.radius + 700 || std::abs(dy) > k.radius + 700) continue;
        c.y = at.y + (dy > 0 ? -2000 : 2000);
        c.x += dx > 0 ? -800 : 800;
    }
    return c;
}

}  // namespace

Steer autopilot() {
    if (!ship || !player || (player->flags & 1)) return {};
    const Vec& at = ship->world;
    Aim c = stage == 0 ? courseInSpace(at) : courseInCanyon(at);
    auto way = [](i32 d) { return d > 250 ? 1 : d < -250 ? -1 : 0; };
    // The ship slides on for a moment after the mouse has come to rest.
    const Vec& speed = ship->motion->speed;
    // Mouse down is nose up, and y points down.
    return {way(c.x - at.x - speed.x / 8), -way(c.y - at.y - speed.y / 8), c.fire};
}

void keepShieldUp() {
    static i32 full;
    if (!ship || !ship->colliders || (player->flags & 1)) return;
    full = std::max(full, ship->colliders->health);
    ship->colliders->health = full;
}

}  // namespace fly

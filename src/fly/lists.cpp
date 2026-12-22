// Lists and pools, and an object's motion record.
#include "functions.h"

namespace fly {

Node* take(Pool* pool, bool clear) {
    Node* n = pool->free;
    if (!n) return nullptr;
    pool->free = n->next;
    pool->freeCount--;
    if (clear)
        memset(n, 0, pool->size);
    else
        n->next = n->prev = nullptr;
    return n;
}

bool giveBack(Pool* pool, Node* node) {
    node->prev.a = 0xdead;
    node->next = pool->free;
    pool->free = node;
    pool->freeCount++;
    return true;
}

bool link(Ptr<Node>* head, Node* node) {
    Node* first = *head;
    node->next = first;
    node->prev.a = addressOf(head);
    *head = node;
    if (first) first->prev = node;
    return true;
}

bool unlink(Node* node) {
    if (node->next) node->next->prev = node->prev;
    node->prev->next = node->next;
    node->next = node->prev = nullptr;
    return true;
}

void resetPool(Pool* pool) {
    pool->freeCount = pool->count;
    pool->free = nullptr;
    u32 a = pool->store.a;
    for (u32 i = 0; i < pool->count; i++, a += pool->size) {
        Node& n = at<Node>(a);
        n.next = pool->free;
        n.prev.a = 0xdead;
        pool->free = &n;
    }
}

void resetMotions() { resetPool(&motionPool); }

Motion* giveMotion(Object* o, u32 flags) {
    if (o->motion && !(o->motion->flags & 1)) giveBack(&motionPool, &o->motion->node);
    Motion* m = reinterpret_cast<Motion*>(take(&motionPool, true));
    o->motion = m;
    if (m) m->flags = flags;
    return m;
}

void dropMotion(Object* o) {
    if (!o->motion) return;
    if (!(o->motion->flags & 1)) giveBack(&motionPool, &o->motion->node);
    o->motion = nullptr;
}

// 0x2428b
void forgetCycles() {
    cycles = nullptr;
    resetPool(&cyclePool);
}

}  // namespace fly

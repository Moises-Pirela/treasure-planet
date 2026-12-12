#include "inventory.h"
#include <string.h>

int inventory_count(const inventory *inv, uint32_t item) {
    if (item == 0) return 0;
    int n = 0;
    for (int i = 0; i < INVENTORY_SIZE; ++i)
        if (inv->slots[i].item == item) n += inv->slots[i].count;
    return n;
}

int inventory_used(const inventory *inv) {
    int n = 0;
    for (int i = 0; i < INVENTORY_SIZE; ++i) n += inv->slots[i].item != 0;
    return n;
}

int inventory_room(const inventory *inv, const item_catalog *items, uint32_t item) {
    if (item == 0) return 0;
    int limit = item_stack_limit(items, item), room = 0;
    for (int i = 0; i < INVENTORY_SIZE; ++i) {
        const item_stack *s = &inv->slots[i];
        if (s->item == 0) room += limit;
        else if (s->item == item && s->count < limit) room += limit - s->count;
    }
    return room;
}

bool inventory_add(inventory *inv, const item_catalog *items, uint32_t item, int count) {
    if (item == 0 || count < 1 || inventory_room(inv, items, item) < count) return false;
    int limit = item_stack_limit(items, item);
    for (int i = 0; i < INVENTORY_SIZE && count > 0; ++i) {   // topping up first...
        item_stack *s = &inv->slots[i];
        if (s->item != item || s->count >= limit) continue;
        int n = limit - s->count < count ? limit - s->count : count;
        s->count = (uint16_t)(s->count + n);
        count -= n;
    }
    for (int i = 0; i < INVENTORY_SIZE && count > 0; ++i) {   // ...then new stacks
        item_stack *s = &inv->slots[i];
        if (s->item != 0) continue;
        int n = limit < count ? limit : count;
        s->item = item;
        s->count = (uint16_t)n;
        count -= n;
    }
    return true;
}

bool inventory_remove(inventory *inv, uint32_t item, int count) {
    if (item == 0 || count < 1 || inventory_count(inv, item) < count) return false;
    for (int i = INVENTORY_SIZE - 1; i >= 0 && count > 0; --i) {
        item_stack *s = &inv->slots[i];
        if (s->item != item) continue;
        int n = s->count < count ? s->count : count;
        s->count = (uint16_t)(s->count - n);
        count -= n;
        if (s->count == 0) s->item = 0;
    }
    return true;
}

bool inventory_move(inventory *inv, const item_catalog *items, int from, int to, int count) {
    if (from < 0 || from >= INVENTORY_SIZE || to < 0 || to >= INVENTORY_SIZE || from == to) return false;
    item_stack *a = &inv->slots[from], *b = &inv->slots[to];
    if (a->item == 0) return false;
    bool all = count <= 0 || count >= a->count;
    if (all) count = a->count;
    if (b->item == 0) {
        b->item = a->item;
        b->count = (uint16_t)count;
    } else if (b->item == a->item) {
        int fit = item_stack_limit(items, a->item) - b->count;
        if (fit <= 0) return false;
        if (count > fit) count = fit;
        b->count = (uint16_t)(b->count + count);
    } else {
        if (!all) return false;   // half a stack cannot swap with another item
        item_stack swap = *a;
        *a = *b;
        *b = swap;
        return true;
    }
    a->count = (uint16_t)(a->count - count);
    if (a->count == 0) a->item = 0;
    return true;
}

void inventory_tidy(inventory *inv) {
    for (int i = 0; i < INVENTORY_SIZE; ++i) {
        item_stack *s = &inv->slots[i];
        if (s->count > ITEM_STACK_MAX) s->count = ITEM_STACK_MAX;
        if (s->item == 0 || s->count == 0) memset(s, 0, sizeof(*s));
    }
}

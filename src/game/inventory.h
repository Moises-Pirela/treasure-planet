// A player's inventory: a fixed grid of slots, each holding a stack of one item
// (an id from the item database, item_defs.h) and how many. Items of a kind are
// interchangeable, which is what lets vendors and the exchange deal in them by
// id and count.
//
// Plain data and pure functions, like the rest of a character: the server changes
// it (and only the server: a client asks), the backend keeps it with the rest of the
// character (social.h), and the client is sent it whole after every change.
// Adding and removing are all or nothing, so a trade never half happens.
//
// How many stack in a slot is the definition's business (item_stack_limit). A
// definition may change after players hold the item, so a stack larger than its
// item's limit is left as it is: it is only never grown past the limit.
#ifndef TP_INVENTORY_H
#define TP_INVENTORY_H

#include "item_defs.h"

#define INVENTORY_SIZE 40

struct item_stack {
    uint32_t item;               // item_def id; 0: the slot is empty
    uint16_t count;              // 1..ITEM_STACK_MAX when there is an item, 0 when not
};
struct inventory {
    item_stack slots[INVENTORY_SIZE];
};

int inventory_count(const inventory *inv, uint32_t item);
int inventory_used(const inventory *inv);   // slots with something in them
// How many more of an item would fit: topping up its stacks, then empty slots.
int inventory_room(const inventory *inv, const item_catalog *items, uint32_t item);
// All `count` or none: false (nothing changed) when they do not fit, or for item 0
// or a count below 1. Tops up the item's stacks first, in slot order.
bool inventory_add(inventory *inv, const item_catalog *items, uint32_t item, int count);
// All `count` or none: false when there are fewer. Takes from the last stacks first.
bool inventory_remove(inventory *inv, uint32_t item, int count);
// A player rearranging: `count` (0, or anything past the stack: all of it) from one
// slot to another. Onto an empty slot it moves (splitting the stack when not all
// of it); onto the same item it merges as far as the limit allows; onto another
// item the whole stack swaps places. False when nothing could move.
bool inventory_move(inventory *inv, const item_catalog *items, int from, int to, int count);
// Puts right what cannot be: counts past ITEM_STACK_MAX, empty slots with counts,
// counts with no item. For characters from elsewhere (the backend, old saves).
void inventory_tidy(inventory *inv);

#endif

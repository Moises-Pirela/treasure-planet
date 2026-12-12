// Item definitions: what each kind of item is. Gear, consumables, crafting
// materials, recipes and trade goods are all one record: a name, a type, a tier
// and a base value (what the economy prices it from), how many stack in one slot,
// and for a recipe the item it makes.
//
// The definitions are content, and content is the server's: they live in the item
// database (src/db/item_db.h), which only the server and the editor (treasure_items)
// open. Nothing about them is compiled into the client or shipped beside it; a
// client learns the definitions of the items it is shown, over the wire
// (MSG_ITEM_DEFS), and keeps them in memory in a catalogue of its own.
//
// An item is named everywhere by its id, which the database hands out and never
// hands out again, so an inventory holding an item stays meaningful whatever
// becomes of the definition: a removed (retired) item is still shown and held, just
// no longer handed out.
#ifndef TP_ITEM_DEFS_H
#define TP_ITEM_DEFS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum item_type {
    ITEM_TYPE_GEAR,              // worn or wielded: one to a slot (item_slot), never stacked
    ITEM_TYPE_CONSUMABLE,        // used up: food, medicine, ammunition
    ITEM_TYPE_MATERIAL,          // what recipes are made from: ore, timber, cloth
    ITEM_TYPE_RECIPE,            // teaches how to make an item (`makes`)
    ITEM_TYPE_TRADE_GOOD,        // bought in one port to be sold in another: the cargo of the economy
    ITEM_TYPE_COUNT
};

enum item_flag {
    ITEM_FLAG_RETIRED = 1u << 0, // no longer handed out (vendors, loot, grants); what players hold stays theirs
    ITEM_FLAG_BOUND = 1u << 1,   // cannot change hands between players (the exchange, trades)
};
#define ITEM_FLAGS_KNOWN (ITEM_FLAG_RETIRED | ITEM_FLAG_BOUND)

#define ITEM_KEY_CAPACITY 32     // the editor's handle: lower case, digits and '_', starting with a letter
#define ITEM_NAME_CAPACITY 48    // what players see
#define ITEM_TEXT_CAPACITY 160   // a line of description, may be empty
#define ITEM_TIER_MIN 1
#define ITEM_TIER_MAX 10
#define ITEM_STACK_MAX 9999      // the most of one item in one inventory slot
#define ITEM_VALUE_MAX 1000000000u   // doubloons
#define ITEM_NO_SLOT 0xFF        // the slot of anything that is not gear

struct item_def {
    uint32_t id;                 // 0 is no item; handed out by the database, never reused
    char key[ITEM_KEY_CAPACITY]; // unique; the database's, not sent to clients
    char name[ITEM_NAME_CAPACITY];
    char text[ITEM_TEXT_CAPACITY];
    uint8_t type;                // item_type
    uint8_t slot;                // item_slot for gear, ITEM_NO_SLOT otherwise
    uint8_t tier;                // ITEM_TIER_MIN..ITEM_TIER_MAX
    uint8_t flags;               // item_flag
    uint32_t value;              // base value in doubloons: what vendors and the exchange start from
    uint16_t stack;              // most in one inventory slot: 1 for gear
    uint32_t makes;              // a recipe's product (an item id); 0 for everything else
};

// Definitions by id, sorted, for lookups. The server's is the database loaded; a
// client's holds what the server has sent it.
struct item_catalog {
    item_def *defs;              // sorted by id
    int count, capacity;
    uint32_t next_id;            // what the next new item will be: ids are never reused
    uint32_t revision;           // which save of the database this is (the editor's check against clobbering)
};

void item_catalog_init(item_catalog *c);
void item_catalog_free(item_catalog *c);
const item_def *item_catalog_find(const item_catalog *c, uint32_t id);
const item_def *item_catalog_find_key(const item_catalog *c, const char *key);
// Inserts, or replaces the definition with the same id. False for id 0 or no memory.
bool item_catalog_put(item_catalog *c, const item_def *def);
bool item_catalog_erase(item_catalog *c, uint32_t id);
// How many of an item go in one inventory slot: 1 for an item the catalogue does
// not know (so nothing unknown is ever merged), its `stack` otherwise.
int item_stack_limit(const item_catalog *c, uint32_t id);
bool item_is_retired(const item_def *d);
bool item_is_bound(const item_def *d);

// The rules every definition keeps, apart from its key (clients are not sent keys)
// and whether what a recipe makes exists (that takes the whole catalogue: item_db).
// NULL when it keeps them, else why not.
const char *item_def_problem(const item_def *d);
bool item_key_valid(const char *key);
// A fresh definition of a type, with that type's defaults (gear: stack 1 and the
// head slot; materials and trade goods stack high).
item_def item_def_default(int type);

const char *item_type_name(int type);    // "gear", "consumable", "material", "recipe", "trade_good"
int item_type_parse(const char *name);   // -1 when none matches
int item_slot_parse(const char *name);   // item_slot by item_slot_name; -1 when none matches

#endif

#include "item_defs.h"
#include "items.h"
#include <stdlib.h>
#include <string.h>

void item_catalog_init(item_catalog *c) {
    memset(c, 0, sizeof(*c));
    c->next_id = 1;
}

void item_catalog_free(item_catalog *c) {
    free(c->defs);
    item_catalog_init(c);
}

// The index of the first definition whose id is not below `id`.
static int lower_bound(const item_catalog *c, uint32_t id) {
    int lo = 0, hi = c->count;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (c->defs[mid].id < id) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

const item_def *item_catalog_find(const item_catalog *c, uint32_t id) {
    if (!c || id == 0) return NULL;
    int i = lower_bound(c, id);
    return i < c->count && c->defs[i].id == id ? &c->defs[i] : NULL;
}

const item_def *item_catalog_find_key(const item_catalog *c, const char *key) {
    if (!c || !key || !key[0]) return NULL;
    for (int i = 0; i < c->count; ++i)
        if (strncmp(c->defs[i].key, key, ITEM_KEY_CAPACITY) == 0) return &c->defs[i];
    return NULL;
}

bool item_catalog_put(item_catalog *c, const item_def *def) {
    if (def->id == 0) return false;
    int i = lower_bound(c, def->id);
    if (i < c->count && c->defs[i].id == def->id) {
        c->defs[i] = *def;
        return true;
    }
    if (c->count == c->capacity) {
        int capacity = c->capacity ? c->capacity * 2 : 64;
        item_def *grown = (item_def *)realloc(c->defs, (size_t)capacity * sizeof(item_def));
        if (!grown) return false;
        c->defs = grown;
        c->capacity = capacity;
    }
    memmove(c->defs + i + 1, c->defs + i, (size_t)(c->count - i) * sizeof(item_def));
    c->defs[i] = *def;
    ++c->count;
    if (def->id >= c->next_id) c->next_id = def->id + 1;
    return true;
}

bool item_catalog_erase(item_catalog *c, uint32_t id) {
    int i = lower_bound(c, id);
    if (id == 0 || i >= c->count || c->defs[i].id != id) return false;
    memmove(c->defs + i, c->defs + i + 1, (size_t)(c->count - i - 1) * sizeof(item_def));
    --c->count;
    return true;
}

int item_stack_limit(const item_catalog *c, uint32_t id) {
    const item_def *d = item_catalog_find(c, id);
    return d ? d->stack : 1;
}

bool item_is_retired(const item_def *d) { return (d->flags & ITEM_FLAG_RETIRED) != 0; }
bool item_is_bound(const item_def *d) { return (d->flags & ITEM_FLAG_BOUND) != 0; }

// Printable ASCII, since that is what the overlay's font draws; `required` text
// must have something in it that is not a space.
static bool text_valid(const char *text, size_t capacity, bool required) {
    size_t n = strnlen(text, capacity);
    if (n == capacity) return false;   // not terminated
    bool seen = false;
    for (size_t i = 0; i < n; ++i) {
        unsigned char ch = (unsigned char)text[i];
        if (ch < 32 || ch > 126) return false;
        if (ch != ' ') seen = true;
    }
    return seen || !required;
}

bool item_key_valid(const char *key) {
    size_t n = strnlen(key, ITEM_KEY_CAPACITY);
    if (n == 0 || n == ITEM_KEY_CAPACITY || key[0] < 'a' || key[0] > 'z') return false;
    for (size_t i = 0; i < n; ++i) {
        char ch = key[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')) return false;
    }
    return true;
}

const char *item_def_problem(const item_def *d) {
    if (d->id == 0) return "the id is 0, which means no item";
    if (!text_valid(d->name, sizeof(d->name), true)) return "the name must be printable ASCII, not empty, and shorter than 48 characters";
    if (!text_valid(d->text, sizeof(d->text), false)) return "the text must be printable ASCII and shorter than 160 characters";
    if (d->type >= ITEM_TYPE_COUNT) return "no such type";
    if (d->tier < ITEM_TIER_MIN || d->tier > ITEM_TIER_MAX) return "the tier must be from 1 to 10";
    if (d->value > ITEM_VALUE_MAX) return "the value must be at most 1,000,000,000";
    if (d->flags & ~ITEM_FLAGS_KNOWN) return "unknown flags";
    if (d->stack < 1 || d->stack > ITEM_STACK_MAX) return "the stack must be from 1 to 9999";
    if (d->type == ITEM_TYPE_GEAR) {
        if (d->slot >= SLOT_COUNT) return "gear needs a slot (head, chest, legs, weapon or trinket)";
        if (d->stack != 1) return "gear does not stack";
    } else if (d->slot != ITEM_NO_SLOT) {
        return "only gear has a slot";
    }
    if (d->type == ITEM_TYPE_RECIPE) {
        if (d->makes == 0) return "a recipe must make something";
        if (d->makes == d->id) return "a recipe cannot make itself";
    } else if (d->makes != 0) {
        return "only recipes make something";
    }
    return NULL;
}

item_def item_def_default(int type) {
    item_def d = {};
    d.type = (uint8_t)type;
    d.tier = ITEM_TIER_MIN;
    d.slot = type == ITEM_TYPE_GEAR ? (uint8_t)SLOT_HEAD : (uint8_t)ITEM_NO_SLOT;
    switch (type) {
    case ITEM_TYPE_GEAR: d.stack = 1; break;
    case ITEM_TYPE_CONSUMABLE: d.stack = 100; break;
    case ITEM_TYPE_RECIPE: d.stack = 10; break;
    default: d.stack = 999; break;
    }
    return d;
}

static const char *const TYPE_NAMES[ITEM_TYPE_COUNT] = {"gear", "consumable", "material", "recipe", "trade_good"};

const char *item_type_name(int type) { return type >= 0 && type < ITEM_TYPE_COUNT ? TYPE_NAMES[type] : "?"; }

int item_type_parse(const char *name) {
    for (int i = 0; i < ITEM_TYPE_COUNT; ++i)
        if (strcmp(name, TYPE_NAMES[i]) == 0) return i;
    return -1;
}

int item_slot_parse(const char *name) {
    for (int i = 0; i < SLOT_COUNT; ++i)
        if (strcmp(name, item_slot_name(i)) == 0) return i;
    return -1;
}

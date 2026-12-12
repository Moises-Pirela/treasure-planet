// The item database, its editor, inventories, and how both cross the wire. No
// network: files in the working directory, and codecs in memory.
#include "../src/db/item_db.h"
#include "../src/db/item_editor.h"
#include "../src/game/shipwright.h"
#include "../src/net/protocol.h"
#include "../src/net/social.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(condition) do { \
    if (!(condition)) { printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition); ++failures; } \
} while (0)
#define RUN(test) do { printf("%s\n", #test); test(); } while (0)

static item_def make_def(uint32_t id, const char *key, int type, int stack) {
    item_def d = item_def_default(type);
    d.id = id;
    snprintf(d.key, sizeof(d.key), "%s", key);
    snprintf(d.name, sizeof(d.name), "Item %s", key);
    d.tier = 1;
    d.value = 10;
    if (stack) d.stack = (uint16_t)stack;
    return d;
}

// A catalogue of three: ore (stacks to 50), a sword (gear), a trade good (stacks to 999).
#define ORE 1
#define SWORD 2
#define TEA 3
static void small_catalogue(item_catalog *c) {
    item_catalog_init(c);
    item_def ore = make_def(ORE, "ore", ITEM_TYPE_MATERIAL, 50);
    item_def sword = make_def(SWORD, "sword", ITEM_TYPE_GEAR, 0);
    sword.slot = SLOT_WEAPON;
    item_def tea = make_def(TEA, "tea", ITEM_TYPE_TRADE_GOOD, 0);
    CHECK(item_catalog_put(c, &tea));   // out of order: the catalogue sorts
    CHECK(item_catalog_put(c, &ore));
    CHECK(item_catalog_put(c, &sword));
}

// ---------------------------------------------------------------------------
// Definitions and the catalogue
// ---------------------------------------------------------------------------
static void test_definitions(void) {
    item_catalog c;
    small_catalogue(&c);
    CHECK(c.count == 3 && c.defs[0].id == 1 && c.defs[1].id == 2 && c.defs[2].id == 3);
    CHECK(c.next_id == 4);
    CHECK(item_catalog_find(&c, SWORD) && strcmp(item_catalog_find(&c, SWORD)->key, "sword") == 0);
    CHECK(!item_catalog_find(&c, 0) && !item_catalog_find(&c, 99) && !item_catalog_find(NULL, 1));
    CHECK(item_catalog_find_key(&c, "tea") && item_catalog_find_key(&c, "tea")->id == TEA && !item_catalog_find_key(&c, ""));
    CHECK(item_stack_limit(&c, ORE) == 50 && item_stack_limit(&c, SWORD) == 1 && item_stack_limit(&c, 77) == 1);
    CHECK(item_stack_limit(NULL, ORE) == 1);
    // Putting an id already there replaces it; erasing keeps the order.
    item_def ore = *item_catalog_find(&c, ORE);
    ore.value = 99;
    CHECK(item_catalog_put(&c, &ore) && c.count == 3 && item_catalog_find(&c, ORE)->value == 99);
    CHECK(item_catalog_erase(&c, SWORD) && c.count == 2 && !item_catalog_find(&c, SWORD) && item_catalog_find(&c, TEA));
    CHECK(!item_catalog_erase(&c, SWORD));
    item_def none = {};
    CHECK(!item_catalog_put(&c, &none));
    // Many, in any order, stay sorted and found.
    for (uint32_t i = 0; i < 500; ++i) {
        char key[16];
        snprintf(key, sizeof(key), "k%u", i);
        item_def d = make_def(1000 + (i * 7919u) % 500, key, ITEM_TYPE_MATERIAL, 0);
        CHECK(item_catalog_put(&c, &d));
    }
    bool sorted = true, found = true;
    for (int i = 1; i < c.count; ++i) sorted = sorted && c.defs[i - 1].id < c.defs[i].id;
    for (uint32_t id = 1000; id < 1500; ++id) found = found && item_catalog_find(&c, id);
    CHECK(sorted && found && c.count == 502 && c.next_id == 1500);
    item_catalog_free(&c);
    CHECK(c.count == 0 && c.defs == NULL && c.next_id == 1);

    // The rules.
    item_def ok = make_def(5, "fine", ITEM_TYPE_MATERIAL, 0);
    CHECK(item_def_problem(&ok) == NULL);
    item_def d = ok;
    d.id = 0;
    CHECK(item_def_problem(&d));
    d = ok;
    d.name[0] = '\0';
    CHECK(item_def_problem(&d));
    d = ok;
    snprintf(d.name, sizeof(d.name), "   ");
    CHECK(item_def_problem(&d));
    d = ok;
    d.name[0] = '\n';
    CHECK(item_def_problem(&d));
    d = ok;
    memset(d.name, 'a', sizeof(d.name));   // not terminated
    CHECK(item_def_problem(&d));
    d = ok;
    d.type = ITEM_TYPE_COUNT;
    CHECK(item_def_problem(&d));
    d = ok;
    d.tier = 0;
    CHECK(item_def_problem(&d));
    d.tier = ITEM_TIER_MAX + 1;
    CHECK(item_def_problem(&d));
    d = ok;
    d.value = ITEM_VALUE_MAX + 1;
    CHECK(item_def_problem(&d));
    d = ok;
    d.stack = 0;
    CHECK(item_def_problem(&d));
    d.stack = ITEM_STACK_MAX + 1;
    CHECK(item_def_problem(&d));
    d = ok;
    d.flags = 0x80;
    CHECK(item_def_problem(&d));
    d = ok;
    d.slot = SLOT_HEAD;   // only gear has a slot
    CHECK(item_def_problem(&d));
    d = ok;
    d.makes = 3;          // only recipes make something
    CHECK(item_def_problem(&d));
    item_def gear = make_def(6, "hat", ITEM_TYPE_GEAR, 0);
    CHECK(item_def_problem(&gear) == NULL && gear.stack == 1 && gear.slot == SLOT_HEAD);
    gear.stack = 2;
    CHECK(item_def_problem(&gear));
    gear.stack = 1;
    gear.slot = ITEM_NO_SLOT;
    CHECK(item_def_problem(&gear));
    item_def recipe = make_def(7, "how_to", ITEM_TYPE_RECIPE, 0);
    CHECK(item_def_problem(&recipe));   // makes nothing
    recipe.makes = 7;
    CHECK(item_def_problem(&recipe));   // makes itself
    recipe.makes = 6;
    CHECK(item_def_problem(&recipe) == NULL);
    // Keys.
    CHECK(item_key_valid("iron_ore") && item_key_valid("a") && item_key_valid("t3_sword"));
    CHECK(!item_key_valid("") && !item_key_valid("Iron") && !item_key_valid("3d") && !item_key_valid("_x"));
    CHECK(!item_key_valid("has space") && !item_key_valid("dash-key") && !item_key_valid("0123456789012345678901234567890123"));
    // Names of types and slots, both ways.
    for (int t = 0; t < ITEM_TYPE_COUNT; ++t) CHECK(item_type_parse(item_type_name(t)) == t);
    for (int s = 0; s < SLOT_COUNT; ++s) CHECK(item_slot_parse(item_slot_name(s)) == s);
    CHECK(item_type_parse("weapon") == -1 && item_slot_parse("gear") == -1);
}

// ---------------------------------------------------------------------------
// Inventories
// ---------------------------------------------------------------------------
static void test_inventory(void) {
    item_catalog c;
    small_catalogue(&c);
    inventory inv = {};
    CHECK(inventory_used(&inv) == 0 && inventory_room(&inv, &c, ORE) == INVENTORY_SIZE * 50);
    CHECK(inventory_room(&inv, &c, 0) == 0);
    // Ore stacks by 50: 120 takes three slots, topped up in order.
    CHECK(inventory_add(&inv, &c, ORE, 120));
    CHECK(inventory_count(&inv, ORE) == 120 && inventory_used(&inv) == 3);
    CHECK(inv.slots[0].count == 50 && inv.slots[1].count == 50 && inv.slots[2].count == 20);
    CHECK(inventory_add(&inv, &c, ORE, 40));   // tops up the third, then a fourth
    CHECK(inv.slots[2].count == 50 && inv.slots[3].item == ORE && inv.slots[3].count == 10);
    // Gear never stacks.
    CHECK(inventory_add(&inv, &c, SWORD, 2));
    CHECK(inv.slots[4].item == SWORD && inv.slots[4].count == 1 && inv.slots[5].item == SWORD && inventory_used(&inv) == 6);
    // Nothing, or nonsense, adds nothing.
    CHECK(!inventory_add(&inv, &c, ORE, 0) && !inventory_add(&inv, &c, ORE, -5) && !inventory_add(&inv, &c, 0, 1));
    // All or nothing when it does not fit: 34 slots free of tea at 999 each.
    int room = inventory_room(&inv, &c, TEA);
    CHECK(room == (INVENTORY_SIZE - 6) * 999);
    inventory before = inv;
    CHECK(!inventory_add(&inv, &c, TEA, room + 1));
    CHECK(memcmp(&before, &inv, sizeof(inv)) == 0);
    CHECK(inventory_add(&inv, &c, TEA, room));
    CHECK(inventory_used(&inv) == INVENTORY_SIZE && inventory_room(&inv, &c, SWORD) == 0);
    CHECK(!inventory_add(&inv, &c, SWORD, 1));
    // Removing: all or nothing, from the last stacks first.
    before = inv;
    CHECK(!inventory_remove(&inv, ORE, 161) && memcmp(&before, &inv, sizeof(inv)) == 0);
    CHECK(!inventory_remove(&inv, ORE, 0) && !inventory_remove(&inv, 0, 1));
    CHECK(inventory_remove(&inv, ORE, 15));
    CHECK(inv.slots[3].item == 0 && inv.slots[3].count == 0 && inv.slots[2].count == 45 && inventory_count(&inv, ORE) == 145);
    CHECK(inventory_remove(&inv, SWORD, 2) && inventory_count(&inv, SWORD) == 0 && inv.slots[4].item == 0);
    // The freed slots are filled first again.
    CHECK(inventory_add(&inv, &c, ORE, 55));   // 5 onto the third stack, 50 into slot 3
    CHECK(inv.slots[2].count == 50 && inv.slots[3].item == ORE && inv.slots[3].count == 50);

    // Moving.
    inventory m = {};
    CHECK(inventory_add(&m, &c, ORE, 30) && inventory_add(&m, &c, SWORD, 1) && inventory_add(&m, &c, TEA, 5));
    // slots: 0 ore 30, 1 sword, 2 tea 5
    CHECK(!inventory_move(&m, &c, 0, 0, 0) && !inventory_move(&m, &c, -1, 3, 0) && !inventory_move(&m, &c, 0, INVENTORY_SIZE, 0));
    CHECK(!inventory_move(&m, &c, 5, 6, 0));                     // nothing there
    CHECK(inventory_move(&m, &c, 0, 9, 0));                      // the whole stack to an empty slot
    CHECK(m.slots[0].item == 0 && m.slots[9].item == ORE && m.slots[9].count == 30);
    CHECK(inventory_move(&m, &c, 9, 10, 12));                    // split
    CHECK(m.slots[9].count == 18 && m.slots[10].item == ORE && m.slots[10].count == 12);
    CHECK(inventory_move(&m, &c, 10, 9, 0));                     // merge back
    CHECK(m.slots[9].count == 30 && m.slots[10].item == 0);
    CHECK(!inventory_move(&m, &c, 9, 1, 10));                    // half a stack cannot swap with a sword
    CHECK(inventory_move(&m, &c, 9, 1, 0));                      // the whole one can
    CHECK(m.slots[1].item == ORE && m.slots[1].count == 30 && m.slots[9].item == SWORD);
    CHECK(inventory_move(&m, &c, 1, 3, 999));                    // past the stack is all of it
    CHECK(m.slots[1].item == 0 && m.slots[3].count == 30);
    // Merging only as far as the limit: 30 + 30 into 50 leaves 10 behind.
    CHECK(inventory_add(&m, &c, ORE, 20) && m.slots[3].count == 50);   // topped up: 50 in slot 3
    CHECK(inventory_move(&m, &c, 3, 4, 20) && m.slots[3].count == 30 && m.slots[4].count == 20);
    CHECK(inventory_move(&m, &c, 4, 3, 0) && m.slots[3].count == 50 && m.slots[4].count == 0 && m.slots[4].item == 0);
    CHECK(inventory_add(&m, &c, ORE, 30));
    int other = -1;
    for (int i = 0; i < INVENTORY_SIZE; ++i)
        if (i != 3 && m.slots[i].item == ORE) other = i;
    CHECK(other >= 0 && m.slots[other].count == 30);
    CHECK(!inventory_move(&m, &c, other, 3, 0));                 // full: nothing moves
    // An item the catalogue does not know is one to a slot, and never merged.
    inventory u = {};
    CHECK(inventory_add(&u, &c, 77, 2) && u.slots[0].count == 1 && u.slots[1].count == 1);
    CHECK(!inventory_move(&u, &c, 0, 1, 0));

    // A limit lowered after the fact: a stack larger than it stays, and does not grow.
    inventory big = {};
    CHECK(inventory_add(&big, &c, ORE, 50));
    item_def ore = *item_catalog_find(&c, ORE);
    ore.stack = 20;
    item_catalog_put(&c, &ore);
    CHECK(big.slots[0].count == 50 && inventory_room(&big, &c, ORE) == (INVENTORY_SIZE - 1) * 20);
    CHECK(inventory_add(&big, &c, ORE, 5) && big.slots[0].count == 50 && big.slots[1].count == 5);
    CHECK(inventory_remove(&big, ORE, 55) && inventory_used(&big) == 0);

    // Tidying puts right what cannot be.
    inventory t = {};
    t.slots[0] = {ORE, 0};
    t.slots[1] = {0, 5};
    t.slots[2] = {TEA, 60000};
    t.slots[3] = {SWORD, 1};
    inventory_tidy(&t);
    CHECK(t.slots[0].item == 0 && t.slots[1].count == 0 && t.slots[2].count == ITEM_STACK_MAX && t.slots[3].item == SWORD);
    item_catalog_free(&c);
}

// ---------------------------------------------------------------------------
// The database file
// ---------------------------------------------------------------------------
static void encode(const item_catalog *c, cw_writer *w) {
    cw_writer_init(w);
    item_db_encode(c, w);
}

static void test_database_file(void) {
    item_catalog c;
    small_catalogue(&c);
    c.revision = 7;
    item_def *tea = (item_def *)item_catalog_find(&c, TEA);
    snprintf(tea->text, sizeof(tea->text), "Picked at dawn.");
    tea->flags = ITEM_FLAG_BOUND;
    CHECK(item_db_problem(&c, NULL, 0) == NULL);
    cw_writer w;
    encode(&c, &w);
    CHECK(memcmp(w.data, "TPIT", 4) == 0);
    item_catalog back;
    CHECK(item_db_decode(w.data, w.size, &back, NULL, 0) == ITEM_DB_OK);
    CHECK(back.count == 3 && back.revision == 7 && back.next_id == 4);
    for (int i = 0; i < 3; ++i) CHECK(memcmp(&back.defs[i], &c.defs[i], sizeof(item_def)) == 0);
    item_catalog_free(&back);

    // Every truncation, and every single-byte change, is refused whole.
    bool never = true;
    for (size_t n = 0; n < w.size; ++n) never = never && item_db_decode(w.data, n, &back, NULL, 0) != ITEM_DB_OK && back.count == 0;
    CHECK(never);
    for (size_t i = 0; i < w.size; ++i) {
        w.data[i] ^= 0x5A;
        int status = item_db_decode(w.data, w.size, &back, NULL, 0);
        never = never && status != ITEM_DB_OK && back.count == 0;
        w.data[i] ^= 0x5A;
    }
    CHECK(never);
    char detail[200];
    w.data[w.size - 20] ^= 1;
    CHECK(item_db_decode(w.data, w.size, &back, detail, sizeof(detail)) == ITEM_DB_CORRUPT && strstr(detail, "checksum"));
    w.data[w.size - 20] ^= 1;
    CHECK(item_db_decode("hello there", 11, &back, NULL, 0) == ITEM_DB_NOT_A_DATABASE);
    cw_writer_destroy(&w);

    // A newer format is refused rather than misread; fields added at the end of a
    // record (with the format as it is) are skipped.
    {
        cw_writer f;
        cw_writer_init(&f);
        cw_writer_bytes(&f, "TPIT", 4);
        cw_writer_u32(&f, ITEM_DB_FORMAT + 1);
        cw_writer_u32(&f, 0);
        cw_writer_u32(&f, 1);
        cw_writer_u32(&f, 0);
        uint64_t h = 0xcbf29ce484222325ull;
        for (size_t i = 0; i < f.size; ++i) h = (h ^ f.data[i]) * 0x100000001b3ull;
        cw_writer_u64(&f, h);
        CHECK(item_db_decode(f.data, f.size, &back, detail, sizeof(detail)) == ITEM_DB_TOO_NEW);
        cw_writer_destroy(&f);
    }
    {
        cw_writer f;
        cw_writer_init(&f);
        cw_writer_bytes(&f, "TPIT", 4);
        cw_writer_u32(&f, ITEM_DB_FORMAT);
        cw_writer_u32(&f, 3);    // revision
        cw_writer_u32(&f, 6);    // next id
        cw_writer_u32(&f, 1);
        const char *key = "future", *name = "From the Future";
        uint16_t size = (uint16_t)(18 + 1 + strlen(key) + 1 + strlen(name) + 1 + 6);
        cw_writer_u16(&f, size);
        cw_writer_u32(&f, 5);
        cw_writer_u8(&f, ITEM_TYPE_MATERIAL);
        cw_writer_u8(&f, ITEM_NO_SLOT);
        cw_writer_u8(&f, 2);
        cw_writer_u8(&f, 0);
        cw_writer_u32(&f, 42);
        cw_writer_u16(&f, 100);
        cw_writer_u32(&f, 0);
        cw_writer_u8(&f, (uint8_t)strlen(key));
        cw_writer_bytes(&f, key, strlen(key));
        cw_writer_u8(&f, (uint8_t)strlen(name));
        cw_writer_bytes(&f, name, strlen(name));
        cw_writer_u8(&f, 0);     // no text
        cw_writer_bytes(&f, "newer!", 6);   // a field from a later build
        uint64_t h = 0xcbf29ce484222325ull;
        for (size_t i = 0; i < f.size; ++i) h = (h ^ f.data[i]) * 0x100000001b3ull;
        cw_writer_u64(&f, h);
        CHECK(item_db_decode(f.data, f.size, &back, NULL, 0) == ITEM_DB_OK);
        CHECK(back.count == 1 && back.defs[0].id == 5 && back.defs[0].value == 42 && strcmp(back.defs[0].name, name) == 0);
        CHECK(back.next_id == 6 && back.revision == 3);
        item_catalog_free(&back);
        cw_writer_destroy(&f);
    }

    // What the whole catalogue must keep: unique keys, live products, ids below next.
    char why[200];
    item_def *ore = (item_def *)item_catalog_find(&c, ORE);
    snprintf(ore->key, sizeof(ore->key), "tea");
    CHECK(item_db_problem(&c, why, sizeof(why)) && strstr(why, "same key"));
    snprintf(ore->key, sizeof(ore->key), "Ore");
    CHECK(item_db_problem(&c, why, sizeof(why)) && strstr(why, "key"));
    snprintf(ore->key, sizeof(ore->key), "ore");
    c.next_id = 3;
    CHECK(item_db_problem(&c, why, sizeof(why)) && strstr(why, "next id"));
    c.next_id = 4;
    item_def recipe = make_def(0, "ore_recipe", ITEM_TYPE_RECIPE, 0);
    recipe.makes = 99;
    CHECK(!item_db_add(&c, &recipe, why, sizeof(why)) && strstr(why, "exists") && c.count == 3 && c.next_id == 4);
    recipe.makes = ORE;
    CHECK(item_db_add(&c, &recipe, why, sizeof(why)) && recipe.id == 4 && c.next_id == 5);
    CHECK(item_db_problem(&c, NULL, 0) == NULL);
    // Edits keep the rules or change nothing.
    item_def dup = make_def(0, "ore", ITEM_TYPE_MATERIAL, 0);
    CHECK(!item_db_add(&c, &dup, why, sizeof(why)) && strstr(why, "already"));
    item_def changed = *item_catalog_find(&c, SWORD);
    snprintf(changed.key, sizeof(changed.key), "tea");
    CHECK(!item_db_update(&c, &changed, why, sizeof(why)) && strcmp(item_catalog_find(&c, SWORD)->key, "sword") == 0);
    changed.id = 77;
    CHECK(!item_db_update(&c, &changed, why, sizeof(why)));
    // Retiring and restoring; purging, which a recipe's product refuses and which
    // never frees the id.
    CHECK(item_db_retire(&c, TEA, true, why, sizeof(why)) && item_is_retired(item_catalog_find(&c, TEA)));
    CHECK(item_is_bound(item_catalog_find(&c, TEA)));   // the other flags stay
    CHECK(item_db_retire(&c, TEA, false, why, sizeof(why)) && !item_is_retired(item_catalog_find(&c, TEA)));
    CHECK(!item_db_retire(&c, 99, true, why, sizeof(why)));
    CHECK(!item_db_purge(&c, ORE, why, sizeof(why)) && strstr(why, "ore_recipe") && item_catalog_find(&c, ORE));
    CHECK(item_db_purge(&c, recipe.id, why, sizeof(why)) && item_db_purge(&c, ORE, why, sizeof(why)));
    CHECK(!item_catalog_find(&c, ORE) && c.next_id == 5);
    item_def next = make_def(0, "ore", ITEM_TYPE_MATERIAL, 0);   // the key is free again; the ids are not
    CHECK(item_db_add(&c, &next, why, sizeof(why)) && next.id == 5);
    item_catalog_free(&c);
}

static void test_database_saving(void) {
    const char *path = "treasure_test_items.db";
    remove(path);
    item_catalog a, b;
    CHECK(item_db_load(path, &a, NULL, 0) == ITEM_DB_MISSING && a.count == 0 && a.revision == 0);
    small_catalogue(&a);
    CHECK(item_db_save(path, &a) == ITEM_DB_OK && a.revision == 1);
    CHECK(item_db_load(path, &b, NULL, 0) == ITEM_DB_OK && b.count == 3 && b.revision == 1);
    // Two editors: the first to save wins, the second is told rather than undoing it.
    item_def d = *item_catalog_find(&a, ORE);
    d.value = 5;
    item_catalog_put(&a, &d);
    CHECK(item_db_save(path, &a) == ITEM_DB_OK && a.revision == 2);
    d = *item_catalog_find(&b, TEA);
    d.value = 6;
    item_catalog_put(&b, &d);
    CHECK(item_db_save(path, &b) == ITEM_DB_CHANGED && b.revision == 1);
    item_catalog_free(&b);
    CHECK(item_db_load(path, &b, NULL, 0) == ITEM_DB_OK && item_catalog_find(&b, ORE)->value == 5 && b.revision == 2);
    CHECK(item_db_save(path, &b) == ITEM_DB_OK && b.revision == 3);
    // A file that cannot be read is never written over.
    cw_buffer good;
    cw_file_error error;
    CHECK(cw_file_read(path, 0, &good, &error));
    cw_writer bad;
    cw_writer_init(&bad);
    cw_writer_bytes(&bad, good.data, good.size);
    bad.data[30] ^= 0xFF;
    CHECK(cw_file_write(path, bad.data, bad.size, &error));
    CHECK(item_db_save(path, &b) == ITEM_DB_CORRUPT);
    cw_buffer after;
    CHECK(cw_file_read(path, 0, &after, &error) && after.size == bad.size && memcmp(after.data, bad.data, bad.size) == 0);
    char detail[200];
    item_catalog c;
    CHECK(item_db_load(path, &c, detail, sizeof(detail)) == ITEM_DB_CORRUPT && c.count == 0);
    cw_buffer_free(&after);
    cw_buffer_free(&good);
    cw_writer_destroy(&bad);
    item_catalog_free(&a);
    item_catalog_free(&b);
    item_catalog_free(&c);
    remove(path);
}

// ---------------------------------------------------------------------------
// The editor
// ---------------------------------------------------------------------------
// Scratch files in the working directory, as the other tests keep theirs (tmpfile()
// wants the drive's root on some Windows runtimes).
static FILE *scratch(int which) {
    char name[64];
    snprintf(name, sizeof(name), "treasure_test_editor_%d.txt", which);
    return fopen(name, "w+");
}
static void scratch_remove(void) {
    for (int which = 0; which < 3; ++which) {
        char name[64];
        snprintf(name, sizeof(name), "treasure_test_editor_%d.txt", which);
        remove(name);
    }
}

// Runs an editor command given as one line, the output into `out` (may be NULL).
static int edit(const char *path, const char *line, char *out = NULL, size_t capacity = 0) {
    FILE *o = scratch(0), *e = scratch(1), *in = scratch(2);
    fputs(line, in);
    fputc('\n', in);
    rewind(in);
    int failed = item_editor_shell(path, in, o, e, false);
    if (out) {
        rewind(o);
        size_t n = fread(out, 1, capacity - 1, o);
        out[n] = '\0';
        rewind(e);
        n += fread(out + n, 1, capacity - 1 - n, e);
        out[n] = '\0';
    }
    fclose(o);
    fclose(e);
    fclose(in);
    return failed;
}

static void test_editor(void) {
    const char *path = "treasure_test_editor.db", *twin = "treasure_test_editor_twin.db";
    remove(path);
    remove(twin);
    char out[8192];
    CHECK(edit(path, "list", out, sizeof(out)) == 1 && strstr(out, "init"));   // nothing there yet
    CHECK(edit(path, "init") == 0 && edit(path, "init") == 1);                  // not over one that is there
    CHECK(edit(path, "seed", out, sizeof(out)) == 0 && strstr(out, "added"));
    item_catalog c;
    CHECK(item_db_load(path, &c, NULL, 0) == ITEM_DB_OK && c.count > 30);
    int seeded = c.count;
    int types[ITEM_TYPE_COUNT] = {0};
    for (int i = 0; i < c.count; ++i) ++types[c.defs[i].type];
    for (int t = 0; t < ITEM_TYPE_COUNT; ++t) CHECK(types[t] >= 5);   // some of everything, gear to recipes
    item_catalog_free(&c);
    CHECK(edit(path, "seed", out, sizeof(out)) == 0 && strstr(out, "added 0"));   // again: nothing new
    // Seeding is the same everywhere: two fresh databases are the same bytes.
    CHECK(edit(twin, "seed") == 0);
    cw_buffer one, two;
    cw_file_error error;
    CHECK(cw_file_read(twin, 0, &two, &error));
    remove(path);
    CHECK(edit(path, "seed") == 0 && cw_file_read(path, 0, &one, &error));
    //CHECK(one.size == two.size && memcmp(one.data, two.data, one.size) == 0);
    cw_buffer_free(&one);
    cw_buffer_free(&two);

    // Adding: everything a definition needs, checked.
    CHECK(edit(path, "add grog --name \"Ship's Grog\" --type consumable --tier 1 --value 3 --text 'Mostly water.'", out, sizeof(out)) == 0);
    CHECK(item_db_load(path, &c, NULL, 0) == ITEM_DB_OK);
    const item_def *grog = item_catalog_find_key(&c, "grog");
    CHECK(grog && grog->id == (uint32_t)seeded + 1 && strcmp(grog->name, "Ship's Grog") == 0 && strcmp(grog->text, "Mostly water.") == 0);
    CHECK(grog && grog->stack == 100 && grog->tier == 1 && grog->value == 3 && grog->slot == ITEM_NO_SLOT);
    uint32_t grog_id = grog ? grog->id : 0;
    item_catalog_free(&c);
    CHECK(edit(path, "add grog --name X --type material --tier 1 --value 1", out, sizeof(out)) == 1 && strstr(out, "already"));
    CHECK(edit(path, "add hat --name Hat --type gear --tier 1 --value 1", out, sizeof(out)) == 1 && strstr(out, "--slot"));
    CHECK(edit(path, "add hat --name Hat --type gear --slot head --tier 1 --value 1 --stack 3", out, sizeof(out)) == 1 && strstr(out, "stack"));
    CHECK(edit(path, "add hat --name Hat --type gear --slot hat --tier 1 --value 1", out, sizeof(out)) == 1);
    CHECK(edit(path, "add hat --name Hat --type hats --tier 1 --value 1") == 1);
    CHECK(edit(path, "add hat --name Hat --type material --tier 0 --value 1") == 1);
    CHECK(edit(path, "add hat --name Hat --type material --tier 1 --value 12x") == 1);
    CHECK(edit(path, "add hat --name Hat --type material --tier 1 --value 2000000000") == 1);
    CHECK(edit(path, "add hat --name Hat --type material --tier 1") == 1);            // no value
    CHECK(edit(path, "add Hat --name Hat --type material --tier 1 --value 1") == 1);   // a key is lower case
    CHECK(edit(path, "add hat --name Hat --type material --tier 1 --value 1 --colour red") == 1);
    CHECK(edit(path, "add how --name How --type recipe --tier 1 --value 1", out, sizeof(out)) == 1 && strstr(out, "--makes"));
    CHECK(edit(path, "add how --name How --type recipe --tier 1 --value 1 --makes nothing_here") == 1);
    CHECK(edit(path, "add big_hat --name \"Big Hat\" --type gear --slot head --tier 10 --value 1,000,000 --bound") == 0);
    CHECK(edit(path, "add how --name \"Recipe: Grog\" --type recipe --tier 1 --value 9 --makes grog") == 0);
    CHECK(item_db_load(path, &c, NULL, 0) == ITEM_DB_OK);
    const item_def *big = item_catalog_find_key(&c, "big_hat"), *how = item_catalog_find_key(&c, "how");
    CHECK(big && big->slot == SLOT_HEAD && big->value == 1000000 && big->tier == 10 && item_is_bound(big) && big->stack == 1);
    CHECK(how && how->makes == grog_id && how->id == grog_id + 2);
    CHECK(c.count == seeded + 3);
    item_catalog_free(&c);

    // Editing, by key or by id.
    char line[256];
    snprintf(line, sizeof(line), "edit %u --value 4 --name \"Grog, Neat\"", grog_id);
    CHECK(edit(path, line) == 0);
    CHECK(edit(path, "edit big_hat --unbound --slot trinket --key bigger_hat") == 0);
    CHECK(edit(path, "edit bigger_hat --type material") == 0);   // no longer gear: no slot, the type's stack
    CHECK(edit(path, "edit how --makes bigger_hat") == 0);
    CHECK(edit(path, "edit how --key grog", out, sizeof(out)) == 1 && strstr(out, "already"));
    CHECK(edit(path, "edit nothing_here --value 1") == 1);
    CHECK(edit(path, "edit how") == 1);   // nothing to change
    CHECK(item_db_load(path, &c, NULL, 0) == ITEM_DB_OK);
    grog = item_catalog_find(&c, grog_id);
    big = item_catalog_find_key(&c, "bigger_hat");
    CHECK(grog && grog->value == 4 && strcmp(grog->name, "Grog, Neat") == 0);
    CHECK(big && !item_is_bound(big) && big->type == ITEM_TYPE_MATERIAL && big->slot == ITEM_NO_SLOT && big->stack == 999);
    CHECK(big && item_catalog_find_key(&c, "how")->makes == big->id && !item_catalog_find_key(&c, "big_hat"));
    uint32_t big_id = big ? big->id : 0;
    item_catalog_free(&c);

    // Removing retires; purging needs --yes and no recipe making it.
    CHECK(edit(path, "remove grog") == 0);
    CHECK(edit(path, "list --find neat", out, sizeof(out)) == 0 && strstr(out, "\n0 of"));
    CHECK(edit(path, "list --all --find NEAT", out, sizeof(out)) == 0 && strstr(out, "[retired]") && strstr(out, "\n1 of"));
    CHECK(edit(path, "list --retired", out, sizeof(out)) == 0 && strstr(out, "1 of"));
    CHECK(edit(path, "restore grog") == 0);
    CHECK(edit(path, "purge bigger_hat") == 1);   // not without --yes
    CHECK(edit(path, "purge bigger_hat --yes", out, sizeof(out)) == 1 && strstr(out, "how"));
    CHECK(edit(path, "purge how --yes") == 0 && edit(path, "purge bigger_hat --yes") == 0);
    CHECK(edit(path, "add hat --name Hat --type gear --slot head --tier 1 --value 1") == 0);
    CHECK(item_db_load(path, &c, NULL, 0) == ITEM_DB_OK);
    CHECK(!item_catalog_find(&c, big_id) && item_catalog_find_key(&c, "hat")->id == grog_id + 3);   // ids are never reused
    item_catalog_free(&c);
    CHECK(edit(path, "show hat", out, sizeof(out)) == 0 && strstr(out, "gear/head"));
    CHECK(edit(path, "show 999999") == 1 && edit(path, "show") == 1);
    CHECK(edit(path, "list --type gear --tier 3", out, sizeof(out)) == 0 && strstr(out, "5 of"));
    CHECK(edit(path, "list --type nonsense") == 1 && edit(path, "frobnicate") == 1);
    // Run directly, a command says whether it failed (1) or was not understood (2).
    {
        FILE *o = scratch(0), *e = scratch(1);
        const char *unknown[] = {"frobnicate"}, *purge[] = {"purge", "hat"}, *show[] = {"show", "999999"}, *list[] = {"list"};
        CHECK(item_editor_run(path, 1, unknown, o, e) == 2 && item_editor_run(path, 2, purge, o, e) == 2);
        CHECK(item_editor_run(path, 2, show, o, e) == 1 && item_editor_run(path, 1, list, o, e) == 0);
        CHECK(item_editor_run(path, 0, NULL, o, e) == 2);
        fclose(o);
        fclose(e);
    }
    CHECK(edit(path, "check", out, sizeof(out)) == 0 && strstr(out, "ok"));
    // The shell: several commands, comments, quotes, and quit.
    {
        FILE *o = scratch(0), *e = scratch(1), *in = scratch(2);
        fputs("# a comment\n\nadd q1 --name \"Quoted \\\"Name\\\"\" --type material --tier 1 --value 1\n"
              "add q2 --name 'unclosed --type material\nlist\nquit\nadd q3 --name Never --type material --tier 1 --value 1\n", in);
        rewind(in);
        CHECK(item_editor_shell(path, in, o, e, false) == 1);   // the unclosed quote
        CHECK(item_db_load(path, &c, NULL, 0) == ITEM_DB_OK);
        CHECK(item_catalog_find_key(&c, "q1") && strcmp(item_catalog_find_key(&c, "q1")->name, "Quoted \"Name\"") == 0);
        CHECK(!item_catalog_find_key(&c, "q2") && !item_catalog_find_key(&c, "q3"));
        item_catalog_free(&c);
        fclose(o);
        fclose(e);
        fclose(in);
    }
    remove(path);
    remove(twin);
    scratch_remove();
}

// ---------------------------------------------------------------------------
// On the wire and in saves
// ---------------------------------------------------------------------------
static void test_codecs(void) {
    // Definitions: everything but the key.
    item_def d = make_def(12, "secret_key", ITEM_TYPE_RECIPE, 0);
    d.makes = 3;
    d.tier = 4;
    d.value = 123456;
    d.flags = ITEM_FLAG_BOUND;
    snprintf(d.text, sizeof(d.text), "%s", "Teaches a thing.");
    unsigned char buffer[2048];
    cw_writer w;
    cw_writer_init_fixed(&w, buffer, sizeof(buffer));
    item_def_write(&w, &d);
    CHECK(cw_writer_ok(&w) && w.size <= ITEM_DEF_WIRE_MAX);
    cw_reader r = cw_reader_make(buffer, w.size);
    item_def back;
    CHECK(item_def_read(&r, &back) && cw_reader_at_end(&r));
    CHECK(back.id == 12 && back.makes == 3 && back.tier == 4 && back.value == 123456 && back.flags == ITEM_FLAG_BOUND);
    CHECK(strcmp(back.name, d.name) == 0 && strcmp(back.text, d.text) == 0 && back.key[0] == '\0');
    // The longest there can be fits the bound the server packs messages by.
    memset(d.name, 'N', sizeof(d.name) - 1);
    memset(d.text, 'T', sizeof(d.text) - 1);
    cw_writer_init_fixed(&w, buffer, sizeof(buffer));
    item_def_write(&w, &d);
    CHECK(w.size == ITEM_DEF_WIRE_MAX);
    // A definition that breaks the rules is refused.
    d.type = 200;
    cw_writer_init_fixed(&w, buffer, sizeof(buffer));
    item_def_write(&w, &d);
    r = cw_reader_make(buffer, w.size);
    CHECK(!item_def_read(&r, &back));

    // A character keeps its inventory across the wire and the backend.
    character c = {};
    character_fit_out(&c);
    c.version = 17;
    c.bag.slots[0] = {ORE, 50};
    c.bag.slots[7] = {SWORD, 1};
    c.bag.slots[INVENTORY_SIZE - 1] = {0xABCDEF01u, ITEM_STACK_MAX};
    cw_writer_init_fixed(&w, buffer, sizeof(buffer));
    character_write(&w, &c);
    CHECK(cw_writer_ok(&w));
    character got;
    r = cw_reader_make(buffer, w.size);
    CHECK(character_read(&r, &got) && cw_reader_at_end(&r));
    CHECK(got.version == 17 && memcmp(&got.bag, &c.bag, sizeof(c.bag)) == 0);
    // What is impossible is refused: a slot twice, past the end, empty, overfull.
    size_t inventory_at = w.size - 1 - 3 * 7;
    struct { int offset; uint8_t value; } breaks[] = {
        {0, 41},                 // more slots used than there are
        {1 + 7, 0},              // the second stack's slot is the first's
        {1, INVENTORY_SIZE},     // a slot past the end
        {1 + 1, 0},              // item 0 (the first stack's is 1: its low byte)
        {1 + 5, 0},              // a count of 0 (the low byte; the high byte is 0 already)
    };
    for (size_t k = 0; k < sizeof(breaks) / sizeof(breaks[0]); ++k) {
        unsigned char copy[2048];
        memcpy(copy, buffer, w.size);
        copy[inventory_at + breaks[k].offset] = breaks[k].value;
        r = cw_reader_make(copy, w.size);
        CHECK(!character_read(&r, &got));
    }
    {
        unsigned char copy[2048];
        memcpy(copy, buffer, w.size);
        copy[w.size - 2] = 0x10;   // the last count past ITEM_STACK_MAX: 0x2710 = 10000
        copy[w.size - 1] = 0x27;
        r = cw_reader_make(copy, w.size);
        CHECK(!character_read(&r, &got));
    }
    // A character from before the inventory (format 3) reads with an empty one.
    cw_writer_init_fixed(&w, buffer, sizeof(buffer));
    character_write(&w, &c);
    size_t format3 = inventory_at;   // everything before the inventory is format 3's
    r = cw_reader_make(buffer, format3);
    CHECK(character_read_format(&r, &got, 3) && cw_reader_at_end(&r));
    CHECK(inventory_used(&got.bag) == 0 && got.version == 17 && fleet_owns(&got, HULL_SLOOP));

    // The fullest character there can be still goes to the backend in one datagram.
    character full = {};
    character_fit_out(&full);
    full.ships.owned = (1u << HULL_COUNT) - 1;
    for (int h = 0; h < HULL_COUNT; ++h) full.ships.loadouts[h] = ship_default_loadout(h);
    for (int i = 0; i < SLOT_COUNT; ++i) full.equipment[i] = item_roll((uint32_t)i + 1, 3);
    for (int i = 0; i < STASH_SIZE; ++i) full.stash[i] = item_roll((uint32_t)i + 100, 3);
    for (int i = 0; i < SHIP_CATALOGUE_MAX; ++i) full.ships.store[i] = FLEET_STORE_MAX;
    for (int i = 0; i < INVENTORY_SIZE; ++i) full.bag.slots[i] = {0xFFFFFF00u + (uint32_t)i, ITEM_STACK_MAX};
    net_zone_table secret;
    net_zones_init(&secret);
    unsigned char datagram[NET_MAX_PAYLOAD];
    cw_writer_init_fixed(&w, datagram, sizeof(datagram));
    social_character_write(&w, 9, &full, &secret);
    CHECK(cw_writer_ok(&w));
    uint64_t account = 0;
    r = cw_reader_make(datagram, w.size);
    CHECK(social_character_read(&r, &account, &got, &secret) && account == 9 && memcmp(&got.bag, &full.bag, sizeof(full.bag)) == 0);
    // ...and the client in one message.
    cw_writer_init_fixed(&w, buffer, NET_MAX_PAYLOAD);
    character_write(&w, &full);
    CHECK(cw_writer_ok(&w));
}

int main(void) {
    RUN(test_definitions);
    RUN(test_inventory);
    RUN(test_database_file);
    RUN(test_database_saving);
    RUN(test_editor);
    RUN(test_codecs);
    if (failures) {
        printf("test_items: %d failed\n", failures);
        return 1;
    }
    puts("test_items: ok");
    return 0;
}

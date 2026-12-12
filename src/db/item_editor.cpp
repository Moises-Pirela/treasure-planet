#include "item_editor.h"
#include "item_db.h"
#include "../game/items.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

void item_editor_usage(FILE *out) {
    fputs("commands:\n"
          "  init                       an empty database\n"
          "  seed                       the starter catalogue (keys already there are left alone)\n"
          "  list [--type T] [--tier N] [--find TEXT] [--all | --retired]\n"
          "  show ITEM\n"
          "  add KEY --name NAME --type T --tier N --value V [--slot S] [--stack N] [--makes ITEM] [--text TEXT] [--bound]\n"
          "  edit ITEM [--key KEY] [--name NAME] [--type T] [--tier N] [--value V] [--slot S] [--stack N]\n"
          "            [--makes ITEM] [--text TEXT] [--bound | --unbound]\n"
          "  remove ITEM                retire it: no longer handed out, players keep what they hold\n"
          "  restore ITEM               undo a remove\n"
          "  purge ITEM --yes           delete it for good (its id is never reused)\n"
          "  check                      load the database and check every item\n"
          "  help\n"
          "ITEM is an id or a key. Types: gear, consumable, material, recipe, trade_good.\n"
          "Slots (gear only): head, chest, legs, weapon, trinket. Tiers 1 to 10. Values in doubloons.\n",
          out);
}

// ---------------------------------------------------------------------------
// The starter catalogue: enough of every type to build vendors, recipes and the
// exchange against. It lives here, in the editor, and reaches the game only by way
// of the database. A fresh database seeded gets the same ids on every machine.
// ---------------------------------------------------------------------------
struct seed_item {
    const char *key, *name;
    int type, slot, tier;
    uint32_t value;
    int stack;                   // 0: the type's default
    const char *makes;           // a recipe's product, by key
    const char *text;
};
static const seed_item SEED[] = {
    // Gear: a piece for every slot at tiers 1 to 3.
    {"spacers_cap", "Spacer's Cap", ITEM_TYPE_GEAR, SLOT_HEAD, 1, 40, 0, NULL, "Keeps the solar glare out of your eyes."},
    {"brass_goggles", "Brass Goggles", ITEM_TYPE_GEAR, SLOT_HEAD, 2, 260, 0, NULL, ""},
    {"navigators_helm", "Navigator's Helm", ITEM_TYPE_GEAR, SLOT_HEAD, 3, 1200, 0, NULL, ""},
    {"deckhand_vest", "Deckhand's Vest", ITEM_TYPE_GEAR, SLOT_CHEST, 1, 60, 0, NULL, ""},
    {"leather_longcoat", "Leather Longcoat", ITEM_TYPE_GEAR, SLOT_CHEST, 2, 340, 0, NULL, ""},
    {"etherium_cuirass", "Etherium Cuirass", ITEM_TYPE_GEAR, SLOT_CHEST, 3, 1500, 0, NULL, ""},
    {"work_trousers", "Work Trousers", ITEM_TYPE_GEAR, SLOT_LEGS, 1, 45, 0, NULL, ""},
    {"rigging_boots", "Rigging Boots", ITEM_TYPE_GEAR, SLOT_LEGS, 2, 280, 0, NULL, "Soles that grip a wet yard."},
    {"solar_striders", "Solar Striders", ITEM_TYPE_GEAR, SLOT_LEGS, 3, 1300, 0, NULL, ""},
    {"rusty_cutlass", "Rusty Cutlass", ITEM_TYPE_GEAR, SLOT_WEAPON, 1, 80, 0, NULL, ""},
    {"laser_pistol", "Laser Pistol", ITEM_TYPE_GEAR, SLOT_WEAPON, 2, 450, 0, NULL, ""},
    {"starlit_sabre", "Starlit Sabre", ITEM_TYPE_GEAR, SLOT_WEAPON, 3, 1800, 0, NULL, ""},
    {"brass_compass", "Brass Compass", ITEM_TYPE_GEAR, SLOT_TRINKET, 1, 50, 0, NULL, ""},
    {"captains_spyglass", "Captain's Spyglass", ITEM_TYPE_GEAR, SLOT_TRINKET, 2, 380, 0, NULL, ""},
    {"star_map_locket", "Star Map Locket", ITEM_TYPE_GEAR, SLOT_TRINKET, 3, 2000, 0, NULL, "It opens onto a map of places nobody has charted."},
    // Materials: what recipes are made from.
    {"iron_ore", "Iron Ore", ITEM_TYPE_MATERIAL, ITEM_NO_SLOT, 1, 3, 0, NULL, ""},
    {"timber_plank", "Timber Plank", ITEM_TYPE_MATERIAL, ITEM_NO_SLOT, 1, 2, 0, NULL, ""},
    {"canvas_bolt", "Canvas Bolt", ITEM_TYPE_MATERIAL, ITEM_NO_SLOT, 1, 4, 0, NULL, ""},
    {"copper_wire", "Copper Wire", ITEM_TYPE_MATERIAL, ITEM_NO_SLOT, 1, 5, 0, NULL, ""},
    {"cured_hide", "Cured Hide", ITEM_TYPE_MATERIAL, ITEM_NO_SLOT, 2, 15, 0, NULL, ""},
    {"brass_ingot", "Brass Ingot", ITEM_TYPE_MATERIAL, ITEM_NO_SLOT, 2, 18, 0, NULL, ""},
    {"solar_cloth", "Solar Cloth", ITEM_TYPE_MATERIAL, ITEM_NO_SLOT, 3, 90, 0, NULL, "Woven to drink the light."},
    {"etherium_crystal", "Etherium Crystal", ITEM_TYPE_MATERIAL, ITEM_NO_SLOT, 3, 120, 0, NULL, ""},
    {"star_glass", "Star Glass", ITEM_TYPE_MATERIAL, ITEM_NO_SLOT, 4, 400, 0, NULL, ""},
    // Consumables.
    {"purp", "Purp", ITEM_TYPE_CONSUMABLE, ITEM_NO_SLOT, 1, 2, 0, NULL, "A sweet, squashy fruit."},
    {"ration_tin", "Ration Tin", ITEM_TYPE_CONSUMABLE, ITEM_NO_SLOT, 1, 5, 0, NULL, ""},
    {"med_patch", "Med Patch", ITEM_TYPE_CONSUMABLE, ITEM_NO_SLOT, 2, 25, 0, NULL, ""},
    {"oxygen_canister", "Oxygen Canister", ITEM_TYPE_CONSUMABLE, ITEM_NO_SLOT, 2, 30, 0, NULL, ""},
    {"ether_tonic", "Ether Tonic", ITEM_TYPE_CONSUMABLE, ITEM_NO_SLOT, 3, 90, 0, NULL, ""},
    // Trade goods: cheap where they come from, dear where they do not.
    {"verdant_tea", "Verdant Tea", ITEM_TYPE_TRADE_GOOD, ITEM_NO_SLOT, 1, 12, 0, NULL, "Picked on the terraces of Verdant."},
    {"montressor_spice", "Montressor Spice", ITEM_TYPE_TRADE_GOOD, ITEM_NO_SLOT, 2, 40, 0, NULL, ""},
    {"ember_glassware", "Ember Glassware", ITEM_TYPE_TRADE_GOOD, ITEM_NO_SLOT, 2, 35, 0, NULL, "Blown in the furnaces of Ember."},
    {"azure_pearls", "Azure Pearls", ITEM_TYPE_TRADE_GOOD, ITEM_NO_SLOT, 3, 110, 0, NULL, "From the deep seas of Azure."},
    {"void_silk", "Void Silk", ITEM_TYPE_TRADE_GOOD, ITEM_NO_SLOT, 4, 300, 0, NULL, ""},
    // Recipes: each teaches one item.
    {"recipe_brass_ingot", "Recipe: Brass Ingot", ITEM_TYPE_RECIPE, ITEM_NO_SLOT, 2, 60, 0, "brass_ingot", ""},
    {"recipe_med_patch", "Recipe: Med Patch", ITEM_TYPE_RECIPE, ITEM_NO_SLOT, 2, 75, 0, "med_patch", ""},
    {"pattern_deckhand_vest", "Pattern: Deckhand's Vest", ITEM_TYPE_RECIPE, ITEM_NO_SLOT, 1, 30, 0, "deckhand_vest", ""},
    {"schematic_laser_pistol", "Schematic: Laser Pistol", ITEM_TYPE_RECIPE, ITEM_NO_SLOT, 2, 180, 0, "laser_pistol", ""},
    {"schematic_etherium_cuirass", "Schematic: Etherium Cuirass", ITEM_TYPE_RECIPE, ITEM_NO_SLOT, 3, 600, 0, "etherium_cuirass", ""},
};

// ---------------------------------------------------------------------------
// Parsing
// ---------------------------------------------------------------------------
static bool parse_number(const char *text, uint32_t max, uint32_t *out) {
    if (!text || !*text) return false;
    uint64_t v = 0;
    for (const char *c = text; *c; ++c) {
        if (*c == ',' || *c == '_') continue;   // 1,000,000 and 1_000_000 read as they look
        if (*c < '0' || *c > '9') return false;
        v = v * 10 + (uint64_t)(*c - '0');
        if (v > max) return false;
    }
    *out = (uint32_t)v;
    return true;
}
// Whether `needle` is in `haystack`, whatever the case.
static bool contains(const char *haystack, const char *needle) {
    size_t n = strlen(needle);
    for (const char *h = haystack; *h; ++h) {
        size_t i = 0;
        while (i < n && h[i] && tolower((unsigned char)h[i]) == tolower((unsigned char)needle[i])) ++i;
        if (i == n) return true;
    }
    return n == 0;
}
static bool all_digits(const char *text) {
    if (!*text) return false;
    for (const char *c = text; *c; ++c)
        if (*c < '0' || *c > '9') return false;
    return true;
}
// An item by id or key.
static const item_def *find_item(const item_catalog *c, const char *text) {
    uint32_t id = 0;
    if (all_digits(text)) return parse_number(text, UINT32_MAX, &id) ? item_catalog_find(c, id) : NULL;
    return item_catalog_find_key(c, text);
}
static bool copy_text(char *to, size_t capacity, const char *text, const char *what, FILE *err) {
    if (strlen(text) >= capacity) {
        fprintf(err, "the %s is too long: at most %zu characters\n", what, capacity - 1);
        return false;
    }
    memset(to, 0, capacity);
    memcpy(to, text, strlen(text));
    return true;
}

// The options of add and edit, as given (NULL: not given).
struct fields {
    const char *key, *name, *type, *tier, *value, *slot, *stack, *makes, *text;
    int bound;                   // -1 as it was, 0 unbound, 1 bound
};
static bool parse_fields(int argc, const char *const *argv, int first, fields *f, FILE *err) {
    memset(f, 0, sizeof(*f));
    f->bound = -1;
    for (int i = first; i < argc; ++i) {
        const char *a = argv[i];
        if (!strcmp(a, "--bound")) { f->bound = 1; continue; }
        if (!strcmp(a, "--unbound")) { f->bound = 0; continue; }
        const char **slot = !strcmp(a, "--key") ? &f->key : !strcmp(a, "--name") ? &f->name : !strcmp(a, "--type") ? &f->type
                          : !strcmp(a, "--tier") ? &f->tier : !strcmp(a, "--value") ? &f->value : !strcmp(a, "--slot") ? &f->slot
                          : !strcmp(a, "--stack") ? &f->stack : !strcmp(a, "--makes") ? &f->makes : !strcmp(a, "--text") ? &f->text
                          : NULL;
        if (!slot) {
            fprintf(err, "unknown option %s\n", a);
            return false;
        }
        if (i + 1 >= argc) {
            fprintf(err, "%s needs a value\n", a);
            return false;
        }
        *slot = argv[++i];
    }
    return true;
}
// Writes what was given over `d`. A change of type resets what depends on it (the
// slot, the stack, what a recipe makes) unless those are given too.
static bool apply_fields(const item_catalog *c, item_def *d, const fields *f, FILE *err) {
    if (f->type) {
        int type = item_type_parse(f->type);
        if (type < 0) {
            fprintf(err, "no type %s: gear, consumable, material, recipe or trade_good\n", f->type);
            return false;
        }
        if (type != d->type) {
            if (type == ITEM_TYPE_GEAR && !f->slot) {
                fputs("gear needs --slot: head, chest, legs, weapon or trinket\n", err);
                return false;
            }
            if (type == ITEM_TYPE_RECIPE && !f->makes) {
                fputs("a recipe needs --makes: the item it teaches\n", err);
                return false;
            }
            item_def fresh = item_def_default(type);
            d->type = fresh.type;
            d->stack = fresh.stack;
            d->slot = fresh.slot;
            d->makes = 0;
        }
    }
    if (f->key && !copy_text(d->key, sizeof(d->key), f->key, "key", err)) return false;
    if (f->name && !copy_text(d->name, sizeof(d->name), f->name, "name", err)) return false;
    if (f->text && !copy_text(d->text, sizeof(d->text), f->text, "text", err)) return false;
    uint32_t n = 0;
    if (f->tier) {
        if (!parse_number(f->tier, ITEM_TIER_MAX, &n) || n < ITEM_TIER_MIN) {
            fprintf(err, "the tier must be a number from %d to %d\n", ITEM_TIER_MIN, ITEM_TIER_MAX);
            return false;
        }
        d->tier = (uint8_t)n;
    }
    if (f->value) {
        if (!parse_number(f->value, ITEM_VALUE_MAX, &n)) {
            fprintf(err, "the value must be a whole number of doubloons, at most %u\n", ITEM_VALUE_MAX);
            return false;
        }
        d->value = n;
    }
    if (f->stack) {
        if (!parse_number(f->stack, ITEM_STACK_MAX, &n) || n < 1) {
            fprintf(err, "the stack must be a number from 1 to %d\n", ITEM_STACK_MAX);
            return false;
        }
        d->stack = (uint16_t)n;
    }
    if (f->slot) {
        int slot = item_slot_parse(f->slot);
        if (slot < 0) {
            fprintf(err, "no slot %s: head, chest, legs, weapon or trinket\n", f->slot);
            return false;
        }
        d->slot = (uint8_t)slot;
    }
    if (f->makes) {
        const item_def *product = find_item(c, f->makes);
        if (!product) {
            fprintf(err, "no item %s for the recipe to make\n", f->makes);
            return false;
        }
        d->makes = product->id;
    }
    if (f->bound >= 0) d->flags = (uint8_t)(f->bound ? d->flags | ITEM_FLAG_BOUND : d->flags & ~ITEM_FLAG_BOUND);
    return true;
}

// ---------------------------------------------------------------------------
// Showing
// ---------------------------------------------------------------------------
static void describe_kind(const item_def *d, char *out, size_t capacity) {
    if (d->type == ITEM_TYPE_GEAR) snprintf(out, capacity, "gear/%s", item_slot_name(d->slot));
    else snprintf(out, capacity, "%s", item_type_name(d->type));
}
static void print_row(FILE *out, const item_def *d) {
    char kind[32];
    describe_kind(d, kind, sizeof(kind));
    fprintf(out, "%6u  %-28s %-14s T%-3u %10u %6u  %s%s%s\n", d->id, d->key, kind, d->tier, d->value, d->stack, d->name,
            item_is_retired(d) ? "  [retired]" : "", item_is_bound(d) ? "  [bound]" : "");
}
static void print_item(FILE *out, const item_catalog *c, const item_def *d) {
    char kind[32];
    describe_kind(d, kind, sizeof(kind));
    fprintf(out, "id      %u\nkey     %s\nname    %s\ntype    %s\ntier    %u\nvalue   %u doubloons\nstack   %u\n", d->id, d->key,
            d->name, kind, d->tier, d->value, d->stack);
    if (d->type == ITEM_TYPE_RECIPE) {
        const item_def *product = item_catalog_find(c, d->makes);
        fprintf(out, "makes   %u (%s)\n", d->makes, product ? product->name : "?");
    }
    if (d->text[0]) fprintf(out, "text    %s\n", d->text);
    fprintf(out, "status  %s%s\n", item_is_retired(d) ? "retired (no longer handed out)" : "active",
            item_is_bound(d) ? ", bound (cannot change hands)" : "");
    for (int i = 0; i < c->count; ++i)
        if (c->defs[i].type == ITEM_TYPE_RECIPE && c->defs[i].makes == d->id)
            fprintf(out, "made by %u (%s)\n", c->defs[i].id, c->defs[i].key);
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------
// Loads, complaining when it cannot. A database that is not there is empty, for the
// commands that may start one (`missing_ok`).
static bool load(const char *path, item_catalog *c, bool missing_ok, FILE *err) {
    char detail[200];
    int status = item_db_load(path, c, detail, sizeof(detail));
    if (status == ITEM_DB_OK || (status == ITEM_DB_MISSING && missing_ok)) return true;
    if (status == ITEM_DB_MISSING) fprintf(err, "%s: %s (make one with: init, or seed)\n", path, item_db_status_string(status));
    else fprintf(err, "%s: %s%s%s\n", path, item_db_status_string(status), detail[0] ? ": " : "", detail);
    item_catalog_free(c);
    return false;
}
static bool save(const char *path, item_catalog *c, FILE *err) {
    char why[200];
    if (item_db_problem(c, why, sizeof(why))) {   // never write what would not load
        fprintf(err, "not saved: %s\n", why);
        return false;
    }
    int status = item_db_save(path, c);
    if (status != ITEM_DB_OK) fprintf(err, "%s: not saved: %s\n", path, item_db_status_string(status));
    return status == ITEM_DB_OK;
}

static int command_init(const char *path, FILE *out, FILE *err) {
    item_catalog c;
    int status = item_db_load(path, &c, NULL, 0);
    item_catalog_free(&c);
    if (status != ITEM_DB_MISSING) {
        fprintf(err, "%s is there already\n", path);
        return 1;
    }
    item_catalog_init(&c);
    bool ok = save(path, &c, err);
    if (ok) fprintf(out, "made an empty item database at %s\n", path);
    item_catalog_free(&c);
    return ok ? 0 : 1;
}

static int command_seed(const char *path, FILE *out, FILE *err) {
    item_catalog c;
    if (!load(path, &c, true, err)) return 1;
    int added = 0, kept = 0;
    for (size_t i = 0; i < sizeof(SEED) / sizeof(SEED[0]); ++i) {
        const seed_item *s = &SEED[i];
        if (item_catalog_find_key(&c, s->key)) {
            ++kept;
            continue;
        }
        item_def d = item_def_default(s->type);
        snprintf(d.key, sizeof(d.key), "%s", s->key);
        snprintf(d.name, sizeof(d.name), "%s", s->name);
        snprintf(d.text, sizeof(d.text), "%s", s->text);
        d.slot = (uint8_t)s->slot;
        d.tier = (uint8_t)s->tier;
        d.value = s->value;
        if (s->stack) d.stack = (uint16_t)s->stack;
        if (s->makes) {
            const item_def *product = item_catalog_find_key(&c, s->makes);
            d.makes = product ? product->id : 0;
        }
        char why[200];
        if (!item_db_add(&c, &d, why, sizeof(why))) {
            fprintf(err, "seed item %s: %s\n", s->key, why);   // a mistake in the table above
            item_catalog_free(&c);
            return 1;
        }
        ++added;
    }
    bool ok = added == 0 || save(path, &c, err);
    if (ok) fprintf(out, "added %d items, %d were there already; %d in all\n", added, kept, c.count);
    item_catalog_free(&c);
    return ok ? 0 : 1;
}

static int command_list(const char *path, int argc, const char *const *argv, FILE *out, FILE *err) {
    int type = -1;
    uint32_t tier = 0;
    const char *find = NULL;
    enum { ACTIVE, ALL, RETIRED } which = ACTIVE;
    for (int i = 1; i < argc; ++i) {
        bool more = i + 1 < argc;
        if (!strcmp(argv[i], "--all")) which = ALL;
        else if (!strcmp(argv[i], "--retired")) which = RETIRED;
        else if (!strcmp(argv[i], "--type") && more) {
            type = item_type_parse(argv[++i]);
            if (type < 0) {
                fprintf(err, "no type %s\n", argv[i]);
                return 2;
            }
        } else if (!strcmp(argv[i], "--tier") && more) {
            if (!parse_number(argv[++i], ITEM_TIER_MAX, &tier) || tier < ITEM_TIER_MIN) {
                fprintf(err, "the tier must be a number from %d to %d\n", ITEM_TIER_MIN, ITEM_TIER_MAX);
                return 2;
            }
        } else if (!strcmp(argv[i], "--find") && more) {
            find = argv[++i];
        } else {
            fprintf(err, "list: unknown option %s\n", argv[i]);
            return 2;
        }
    }
    item_catalog c;
    if (!load(path, &c, false, err)) return 1;
    int shown = 0;
    fprintf(out, "%6s  %-28s %-14s %-4s %10s %6s  %s\n", "ID", "KEY", "TYPE", "TIER", "VALUE", "STACK", "NAME");
    for (int i = 0; i < c.count; ++i) {
        const item_def *d = &c.defs[i];
        if (which == ACTIVE && item_is_retired(d)) continue;
        if (which == RETIRED && !item_is_retired(d)) continue;
        if (type >= 0 && d->type != type) continue;
        if (tier && d->tier != tier) continue;
        if (find && !contains(d->name, find) && !contains(d->key, find)) continue;
        print_row(out, d);
        ++shown;
    }
    fprintf(out, "%d of %d items (revision %u)\n", shown, c.count, c.revision);
    item_catalog_free(&c);
    return 0;
}

static int command_show(const char *path, int argc, const char *const *argv, FILE *out, FILE *err) {
    if (argc != 2) {
        fputs("usage: show ITEM\n", err);
        return 2;
    }
    item_catalog c;
    if (!load(path, &c, false, err)) return 1;
    const item_def *d = find_item(&c, argv[1]);
    if (d) print_item(out, &c, d);
    else fprintf(err, "no item %s\n", argv[1]);
    item_catalog_free(&c);
    return d ? 0 : 1;
}

static int command_add(const char *path, int argc, const char *const *argv, FILE *out, FILE *err) {
    fields f;
    if (argc < 2 || argv[1][0] == '-' || !parse_fields(argc, argv, 2, &f, err)) {
        fputs("usage: add KEY --name NAME --type T --tier N --value V [--slot S] [--stack N] [--makes ITEM] [--text TEXT] [--bound]\n", err);
        return 2;
    }
    if (f.key) {
        fputs("add: the key comes first, not as --key\n", err);
        return 2;
    }
    const char *missing = !f.name ? "--name" : !f.type ? "--type" : !f.tier ? "--tier" : !f.value ? "--value" : NULL;
    if (missing) {
        fprintf(err, "add: %s is needed\n", missing);
        return 2;
    }
    item_catalog c;
    if (!load(path, &c, true, err)) return 1;
    item_def d = {};
    d.type = ITEM_TYPE_COUNT;   // so that --type sets every default of the type
    f.key = argv[1];
    char why[200];
    bool ok = apply_fields(&c, &d, &f, err);
    if (ok && !item_db_add(&c, &d, why, sizeof(why))) {
        fprintf(err, "add %s: %s\n", argv[1], why);
        ok = false;
    }
    ok = ok && save(path, &c, err);
    if (ok) fprintf(out, "added item %u, %s (%s)\n", d.id, d.key, d.name);
    item_catalog_free(&c);
    return ok ? 0 : 1;
}

static int command_edit(const char *path, int argc, const char *const *argv, FILE *out, FILE *err) {
    fields f;
    if (argc < 3 || !parse_fields(argc, argv, 2, &f, err)) {
        fputs("usage: edit ITEM [--key KEY] [--name NAME] [--type T] [--tier N] [--value V] [--slot S] [--stack N] [--makes ITEM] [--text TEXT] [--bound | --unbound]\n", err);
        return 2;
    }
    item_catalog c;
    if (!load(path, &c, false, err)) return 1;
    const item_def *found = find_item(&c, argv[1]);
    bool ok = found != NULL;
    if (!ok) fprintf(err, "no item %s\n", argv[1]);
    item_def d = {};
    if (ok) {
        d = *found;
        ok = apply_fields(&c, &d, &f, err);
    }
    char why[200];
    if (ok && !item_db_update(&c, &d, why, sizeof(why))) {
        fprintf(err, "edit %s: %s\n", argv[1], why);
        ok = false;
    }
    ok = ok && save(path, &c, err);
    if (ok) {
        fprintf(out, "changed item %u:\n", d.id);
        print_item(out, &c, item_catalog_find(&c, d.id));
    }
    item_catalog_free(&c);
    return ok ? 0 : 1;
}

enum removal { REMOVE_RETIRE, REMOVE_RESTORE, REMOVE_PURGE };
static int command_remove(const char *path, int argc, const char *const *argv, int how, FILE *out, FILE *err) {
    bool confirmed = argc == 3 && !strcmp(argv[2], "--yes");
    if (argc < 2 || argc > 3 || (argc == 3 && !confirmed)) {
        fprintf(err, "usage: %s ITEM%s\n", argv[0], how == REMOVE_PURGE ? " --yes" : "");
        return 2;
    }
    if (how == REMOVE_PURGE && !confirmed) {
        fputs("purge deletes an item for good, and players holding it will hold an unknown item.\n"
              "Usually remove (retire) is what is wanted. To purge all the same, add --yes.\n", err);
        return 2;
    }
    item_catalog c;
    if (!load(path, &c, false, err)) return 1;
    const item_def *found = find_item(&c, argv[1]);
    bool ok = found != NULL;
    if (!ok) fprintf(err, "no item %s\n", argv[1]);
    item_def d = {};
    if (ok) d = *found;
    char why[200];
    if (ok) {
        ok = how == REMOVE_PURGE ? item_db_purge(&c, d.id, why, sizeof(why))
                                 : item_db_retire(&c, d.id, how == REMOVE_RETIRE, why, sizeof(why));
        if (!ok) fprintf(err, "%s %s: %s\n", argv[0], argv[1], why);
    }
    ok = ok && save(path, &c, err);
    if (ok) {
        const char *done = how == REMOVE_PURGE ? "purged" : how == REMOVE_RETIRE ? "retired" : "restored";
        fprintf(out, "%s item %u, %s (%s)\n", done, d.id, d.key, d.name);
    }
    item_catalog_free(&c);
    return ok ? 0 : 1;
}

static int command_check(const char *path, FILE *out, FILE *err) {
    item_catalog c;
    if (!load(path, &c, false, err)) return 1;
    int by_type[ITEM_TYPE_COUNT] = {0}, retired = 0;
    for (int i = 0; i < c.count; ++i) {
        ++by_type[c.defs[i].type];
        retired += item_is_retired(&c.defs[i]);
    }
    fprintf(out, "%s: ok, revision %u, %d items (%d retired), next id %u\n", path, c.revision, c.count, retired, c.next_id);
    for (int t = 0; t < ITEM_TYPE_COUNT; ++t) fprintf(out, "  %-11s %d\n", item_type_name(t), by_type[t]);
    item_catalog_free(&c);
    return 0;
}

int item_editor_run(const char *path, int argc, const char *const *argv, FILE *out, FILE *err) {
    if (argc < 1) {
        item_editor_usage(err);
        return 2;
    }
    const char *command = argv[0];
    if (!strcmp(command, "help")) {
        item_editor_usage(out);
        return 0;
    }
    bool bare = argc == 1;
    if ((!strcmp(command, "init") || !strcmp(command, "seed") || !strcmp(command, "check")) && !bare) {
        fprintf(err, "usage: %s (it takes nothing more)\n", command);
        return 2;
    }
    if (!strcmp(command, "init")) return command_init(path, out, err);
    if (!strcmp(command, "seed")) return command_seed(path, out, err);
    if (!strcmp(command, "check")) return command_check(path, out, err);
    if (!strcmp(command, "list")) return command_list(path, argc, argv, out, err);
    if (!strcmp(command, "show")) return command_show(path, argc, argv, out, err);
    if (!strcmp(command, "add")) return command_add(path, argc, argv, out, err);
    if (!strcmp(command, "edit")) return command_edit(path, argc, argv, out, err);
    if (!strcmp(command, "remove")) return command_remove(path, argc, argv, REMOVE_RETIRE, out, err);
    if (!strcmp(command, "restore")) return command_remove(path, argc, argv, REMOVE_RESTORE, out, err);
    if (!strcmp(command, "purge")) return command_remove(path, argc, argv, REMOVE_PURGE, out, err);
    fprintf(err, "no command %s (help lists them)\n", command);
    return 2;
}

// ---------------------------------------------------------------------------
// The shell
// ---------------------------------------------------------------------------
#define SHELL_LINE 1024
#define SHELL_WORDS 64

// Splits a line into words in place: spaces separate, quotes ('' or "") keep them,
// and a backslash in double quotes escapes the next character. False on an
// unclosed quote or too many words.
static bool split_words(char *line, char **words, int *count) {
    *count = 0;
    char *read = line, *write = line;
    for (;;) {
        while (*read == ' ' || *read == '\t' || *read == '\r' || *read == '\n') ++read;
        if (!*read) return true;
        if (*count == SHELL_WORDS) return false;
        words[(*count)++] = write;
        char quote = 0;
        while (*read) {
            char ch = *read;
            if (quote) {
                if (ch == quote) {
                    quote = 0;
                    ++read;
                    continue;
                }
                if (ch == '\\' && quote == '"' && read[1]) ch = *++read;
            } else if (ch == '"' || ch == '\'') {
                quote = ch;
                ++read;
                continue;
            } else if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
                break;
            }
            *write++ = ch;
            ++read;
        }
        if (quote) return false;
        bool end = !*read;
        *write++ = '\0';
        if (end) return true;
        ++read;
    }
}

int item_editor_shell(const char *path, FILE *in, FILE *out, FILE *err, bool prompt) {
    int failed = 0;
    char line[SHELL_LINE];
    if (prompt) fprintf(out, "item database %s. Type help for the commands, quit to leave.\n", path);
    for (;;) {
        if (prompt) {
            fputs("items> ", out);
            fflush(out);
        }
        if (!fgets(line, sizeof(line), in)) break;
        char *words[SHELL_WORDS];
        int count = 0;
        if (!split_words(line, words, &count)) {
            fputs("cannot read that line: a quote is not closed, or there are too many words\n", err);
            ++failed;
            continue;
        }
        if (count == 0 || words[0][0] == '#') continue;
        if (!strcmp(words[0], "quit") || !strcmp(words[0], "exit")) break;
        if (item_editor_run(path, count, words, out, err) != 0) ++failed;
        fflush(out);
    }
    if (prompt) fputc('\n', out);
    return failed;
}

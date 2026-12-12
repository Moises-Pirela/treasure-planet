#include "item_db.h"
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define MAGIC "TPIT"
#define MAX_FILE_SIZE ((size_t)64 << 20)   // a million items is about 60 MB; anything larger is not ours

const char *item_db_status_string(int status) {
    switch (status) {
    case ITEM_DB_OK: return "ok";
    case ITEM_DB_MISSING: return "no database there";
    case ITEM_DB_UNREADABLE: return "cannot be read";
    case ITEM_DB_NOT_A_DATABASE: return "not an item database";
    case ITEM_DB_TOO_NEW: return "written by a newer version of the game";
    case ITEM_DB_CORRUPT: return "damaged";
    case ITEM_DB_INVALID: return "holds an item that breaks the rules";
    case ITEM_DB_CHANGED: return "changed by someone else since it was loaded; load it again and redo the change";
    case ITEM_DB_WRITE_FAILED: return "could not be written";
    default: return "?";
    }
}

static void say(char *buffer, size_t capacity, const char *format, ...) {
    if (!buffer || !capacity) return;
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, capacity, format, args);
    va_end(args);
}

static uint64_t fnv1a(const unsigned char *data, size_t size) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < size; ++i) h = (h ^ data[i]) * 0x100000001b3ull;
    return h;
}

static void write_text(cw_writer *w, const char *text, size_t capacity) {
    uint8_t length = (uint8_t)strnlen(text, capacity - 1);
    cw_writer_u8(w, length);
    cw_writer_bytes(w, text, length);
}
static bool read_text(cw_reader *r, char *text, size_t capacity) {
    memset(text, 0, capacity);
    uint8_t length = 0;
    cw_reader_u8(r, &length);
    return length < capacity && cw_reader_bytes(r, text, length);
}

static void write_record(cw_writer *w, const item_def *d) {
    size_t at = w->size;
    cw_writer_u16(w, 0);   // the size, patched below
    cw_writer_u32(w, d->id);
    cw_writer_u8(w, d->type);
    cw_writer_u8(w, d->slot);
    cw_writer_u8(w, d->tier);
    cw_writer_u8(w, d->flags);
    cw_writer_u32(w, d->value);
    cw_writer_u16(w, d->stack);
    cw_writer_u32(w, d->makes);
    write_text(w, d->key, sizeof(d->key));
    write_text(w, d->name, sizeof(d->name));
    write_text(w, d->text, sizeof(d->text));
    if (cw_writer_ok(w)) {
        uint16_t size = (uint16_t)(w->size - at - 2);
        w->data[at] = (unsigned char)(size & 0xFF);
        w->data[at + 1] = (unsigned char)(size >> 8);
    }
}

// One record, from its own bytes: what this format knows, then whatever a newer one
// added, skipped.
static bool read_record(cw_reader *record, item_def *d) {
    memset(d, 0, sizeof(*d));
    cw_reader_u32(record, &d->id);
    cw_reader_u8(record, &d->type);
    cw_reader_u8(record, &d->slot);
    cw_reader_u8(record, &d->tier);
    cw_reader_u8(record, &d->flags);
    cw_reader_u32(record, &d->value);
    cw_reader_u16(record, &d->stack);
    cw_reader_u32(record, &d->makes);
    return cw_reader_ok(record) && read_text(record, d->key, sizeof(d->key)) && read_text(record, d->name, sizeof(d->name))
        && read_text(record, d->text, sizeof(d->text));
}

void item_db_encode(const item_catalog *c, cw_writer *w) {
    size_t start = w->size;
    cw_writer_bytes(w, MAGIC, 4);
    cw_writer_u32(w, ITEM_DB_FORMAT);
    cw_writer_u32(w, c->revision);
    cw_writer_u32(w, c->next_id);
    cw_writer_u32(w, (uint32_t)c->count);
    for (int i = 0; i < c->count; ++i) write_record(w, &c->defs[i]);
    if (cw_writer_ok(w)) cw_writer_u64(w, fnv1a(w->data + start, w->size - start));
}

int item_db_decode(const void *data, size_t size, item_catalog *out, char *detail, size_t detail_size) {
    item_catalog_init(out);
    say(detail, detail_size, "%s", "");
    const unsigned char *bytes = (const unsigned char *)data;
    if (size < 4 || memcmp(bytes, MAGIC, 4) != 0) return ITEM_DB_NOT_A_DATABASE;
    cw_reader r = cw_reader_make(data, size);
    uint32_t format = 0, revision = 0, next_id = 0, count = 0;
    cw_reader_skip(&r, 4);
    cw_reader_u32(&r, &format);
    if (!cw_reader_ok(&r)) return ITEM_DB_CORRUPT;
    if (format > ITEM_DB_FORMAT) {
        say(detail, detail_size, "format %u; this build reads up to %u", format, ITEM_DB_FORMAT);
        return ITEM_DB_TOO_NEW;
    }
    if (format == 0) return ITEM_DB_NOT_A_DATABASE;
    if (size < 8 + 8) return ITEM_DB_CORRUPT;
    uint64_t stored = 0;
    cw_reader tail = cw_reader_make(bytes + size - 8, 8);
    cw_reader_u64(&tail, &stored);
    if (fnv1a(bytes, size - 8) != stored) {
        say(detail, detail_size, "%s", "the checksum does not match");
        return ITEM_DB_CORRUPT;
    }
    r = cw_reader_make(data, size - 8);
    cw_reader_skip(&r, 8);
    cw_reader_u32(&r, &revision);
    cw_reader_u32(&r, &next_id);
    cw_reader_u32(&r, &count);
    if (!cw_reader_ok(&r) || count > cw_reader_remaining(&r) / 2) return ITEM_DB_CORRUPT;
    for (uint32_t i = 0; i < count; ++i) {
        uint16_t record_size = 0;
        cw_reader record;
        item_def d;
        cw_reader_u16(&r, &record_size);
        if (!cw_reader_sub(&r, record_size, &record) || !read_record(&record, &d)) {
            say(detail, detail_size, "record %u of %u cannot be read", i + 1, count);
            item_catalog_free(out);
            return ITEM_DB_CORRUPT;
        }
        if (item_catalog_find(out, d.id)) {
            say(detail, detail_size, "item %u appears twice", d.id);
            item_catalog_free(out);
            return ITEM_DB_INVALID;
        }
        if (!item_catalog_put(out, &d)) {
            say(detail, detail_size, "%s", "out of memory");
            item_catalog_free(out);
            return ITEM_DB_UNREADABLE;
        }
    }
    if (!cw_reader_at_end(&r)) {
        say(detail, detail_size, "%s", "there is more after the last record");
        item_catalog_free(out);
        return ITEM_DB_CORRUPT;
    }
    out->revision = revision;
    if (next_id > out->next_id) out->next_id = next_id;   // put() has it past every id present
    char why[160];
    if (item_db_problem(out, why, sizeof(why))) {
        say(detail, detail_size, "%s", why);
        item_catalog_free(out);
        return ITEM_DB_INVALID;
    }
    return ITEM_DB_OK;
}

int item_db_load(const char *path, item_catalog *out, char *detail, size_t detail_size) {
    item_catalog_init(out);
    say(detail, detail_size, "%s", "");
    cw_buffer buffer;
    cw_file_error error;
    if (!cw_file_read(path, MAX_FILE_SIZE, &buffer, &error)) {
        if (error.status == CW_FILE_ERROR_OPEN && error.errnum == ENOENT) return ITEM_DB_MISSING;
        say(detail, detail_size, "%s (%s)", cw_file_status_string(error.status), error.errnum ? strerror(error.errnum) : "");
        return error.status == CW_FILE_ERROR_TOO_LARGE ? ITEM_DB_NOT_A_DATABASE : ITEM_DB_UNREADABLE;
    }
    int status = item_db_decode(buffer.data, buffer.size, out, detail, detail_size);
    cw_buffer_free(&buffer);
    return status;
}

int item_db_save(const char *path, item_catalog *c) {
    // Still the revision we loaded? A file that is not there is at revision 0.
    item_catalog on_disk;
    int status = item_db_load(path, &on_disk, NULL, 0);
    uint32_t disk_revision = on_disk.revision;
    item_catalog_free(&on_disk);
    if (status == ITEM_DB_MISSING) disk_revision = 0;
    else if (status != ITEM_DB_OK) return status;   // never write over what we cannot read
    if (disk_revision != c->revision) return ITEM_DB_CHANGED;
    ++c->revision;
    cw_writer w;
    cw_writer_init(&w);
    item_db_encode(c, &w);
    cw_file_error error;
    bool ok = cw_writer_ok(&w) && cw_file_write(path, w.data, w.size, &error);
    cw_writer_destroy(&w);
    if (!ok) {
        --c->revision;
        return ITEM_DB_WRITE_FAILED;
    }
    return ITEM_DB_OK;
}

const char *item_db_problem(const item_catalog *c, char *buffer, size_t capacity) {
    for (int i = 0; i < c->count; ++i) {
        const item_def *d = &c->defs[i];
        const char *problem = item_def_problem(d);
        if (problem) {
            say(buffer, capacity, "item %u (%s): %s", d->id, d->key, problem);
            return buffer;
        }
        if (!item_key_valid(d->key)) {
            say(buffer, capacity, "item %u: the key \"%s\" must be lower case letters, digits and '_', starting with a letter",
                d->id, d->key);
            return buffer;
        }
        if (d->id >= c->next_id) {
            say(buffer, capacity, "item %u (%s): the id is not below the next id, %u", d->id, d->key, c->next_id);
            return buffer;
        }
        for (int k = 0; k < i; ++k)
            if (strcmp(c->defs[k].key, d->key) == 0) {
                say(buffer, capacity, "items %u and %u have the same key, %s", c->defs[k].id, d->id, d->key);
                return buffer;
            }
        if (d->type == ITEM_TYPE_RECIPE && !item_catalog_find(c, d->makes)) {
            say(buffer, capacity, "item %u (%s): makes item %u, which does not exist", d->id, d->key, d->makes);
            return buffer;
        }
    }
    return NULL;
}

// What a definition would break in this catalogue, the definition itself included.
static bool acceptable(const item_catalog *c, const item_def *d, char *why, size_t why_size) {
    const char *problem = item_def_problem(d);
    if (problem) {
        say(why, why_size, "%s", problem);
        return false;
    }
    if (!item_key_valid(d->key)) {
        say(why, why_size, "the key \"%s\" must be lower case letters, digits and '_', starting with a letter, and at most %d long",
            d->key, ITEM_KEY_CAPACITY - 1);
        return false;
    }
    const item_def *same = item_catalog_find_key(c, d->key);
    if (same && same->id != d->id) {
        say(why, why_size, "the key %s is item %u's already", d->key, same->id);
        return false;
    }
    if (d->type == ITEM_TYPE_RECIPE && !item_catalog_find(c, d->makes)) {
        say(why, why_size, "a recipe must make an item that exists; there is no item %u", d->makes);
        return false;
    }
    return true;
}

bool item_db_add(item_catalog *c, item_def *d, char *why, size_t why_size) {
    if (c->next_id == 0 || c->next_id == UINT32_MAX) {
        say(why, why_size, "%s", "no ids are left");
        return false;
    }
    item_def fresh = *d;
    fresh.id = c->next_id;
    if (!acceptable(c, &fresh, why, why_size)) return false;
    if (!item_catalog_put(c, &fresh)) {
        say(why, why_size, "%s", "out of memory");
        return false;
    }
    c->next_id = fresh.id + 1;
    d->id = fresh.id;
    return true;
}

bool item_db_update(item_catalog *c, const item_def *d, char *why, size_t why_size) {
    if (!item_catalog_find(c, d->id)) {
        say(why, why_size, "there is no item %u", d->id);
        return false;
    }
    if (!acceptable(c, d, why, why_size)) return false;
    return item_catalog_put(c, d);
}

bool item_db_retire(item_catalog *c, uint32_t id, bool retired, char *why, size_t why_size) {
    const item_def *found = item_catalog_find(c, id);
    if (!found) {
        say(why, why_size, "there is no item %u", id);
        return false;
    }
    item_def d = *found;
    d.flags = (uint8_t)(retired ? d.flags | ITEM_FLAG_RETIRED : d.flags & ~ITEM_FLAG_RETIRED);
    return item_catalog_put(c, &d);
}

bool item_db_purge(item_catalog *c, uint32_t id, char *why, size_t why_size) {
    if (!item_catalog_find(c, id)) {
        say(why, why_size, "there is no item %u", id);
        return false;
    }
    for (int i = 0; i < c->count; ++i)
        if (c->defs[i].type == ITEM_TYPE_RECIPE && c->defs[i].makes == id) {
            say(why, why_size, "recipe %u (%s) makes it: change or purge that first", c->defs[i].id, c->defs[i].key);
            return false;
        }
    return item_catalog_erase(c, id);   // next_id stays where it is, so the id is never used again
}

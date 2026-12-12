// The item database: every item definition there is (item_defs.h), in one local
// file that the server loads at startup and the editor (treasure_items) changes.
// Nothing else opens it, and the client never links this: a client is told about
// items over the wire, one definition at a time, as it needs them.
//
// Local and self-contained so that any machine that builds the game can run one
// with no server to install: a single binary file, written the way characters are
// (cw_file: to a temporary, flushed, then renamed over the old one, so a crash
// mid-write leaves the old file whole), with a checksum to catch a damaged one.
// Everything that touches the file goes through this header, so moving to a
// database server later changes this file's .cpp and nothing that uses it.
//
// Layout, little-endian:
//   "TPIT", u32 format, u32 revision, u32 next_id, u32 count,
//   count records, each a u16 size and then that many bytes:
//       u32 id, u8 type, u8 slot, u8 tier, u8 flags, u32 value, u16 stack, u32 makes,
//       key, name, text (each a u8 length and the characters)
//   u64 FNV-1a of everything before it.
// A record says its size, so fields added at the end of a record later are skipped
// by an older reader, and such an addition keeps the format number: a newer reader
// knows a short record for an older one and gives the fields it lacks their
// defaults. The format number changes only for what an older reader could not skip,
// and a file of a newer format is refused (ITEM_DB_TOO_NEW) rather than misread.
//
// Ids are handed out from next_id and never again, purged or not, so an id in
// someone's inventory can never come to mean another item. Removing an item
// retires it (ITEM_FLAG_RETIRED): it is no longer handed out, and whoever holds it
// keeps it. Purging deletes the record for good, and is refused while a recipe
// still makes it.
//
// Every save bumps the revision, and a save is refused when the file's revision is
// no longer the one that was loaded: two editors at once cannot silently undo each
// other's work.
#ifndef TP_ITEM_DB_H
#define TP_ITEM_DB_H

#include "../ecs/clockwork.h"
#include "../game/item_defs.h"

#define ITEM_DB_FORMAT 1
#define ITEM_DB_DEFAULT_PATH "items.db"

enum item_db_status {
    ITEM_DB_OK,
    ITEM_DB_MISSING,             // no file there
    ITEM_DB_UNREADABLE,          // there, but it could not be read
    ITEM_DB_NOT_A_DATABASE,      // not an item database at all
    ITEM_DB_TOO_NEW,             // from a newer format than this build reads
    ITEM_DB_CORRUPT,             // damaged: the checksum or the framing is wrong
    ITEM_DB_INVALID,             // whole, but an item breaks the rules (item_db_problem)
    ITEM_DB_CHANGED,             // saved by someone else since it was loaded
    ITEM_DB_WRITE_FAILED,
};
const char *item_db_status_string(int status);

// Loads into `out`, which is initialised first (so it is always safe to free).
// On failure `detail` (if given) says more.
int item_db_load(const char *path, item_catalog *out, char *detail, size_t detail_size);
// Writes the catalogue, whose revision must be the file's (0 for a file that does
// not exist yet); on success the revision is one more, in both.
int item_db_save(const char *path, item_catalog *c);
// The file's contents, in memory.
void item_db_encode(const item_catalog *c, cw_writer *w);
int item_db_decode(const void *data, size_t size, item_catalog *out, char *detail, size_t detail_size);

// Whether the whole catalogue keeps the rules: every definition (item_def_problem),
// every key valid and unique, every id below next_id, every recipe making an item
// that exists. NULL if so, else the first problem, written into `buffer`.
const char *item_db_problem(const item_catalog *c, char *buffer, size_t capacity);

// Edits, in memory: the editor's, then saved. Each keeps the catalogue valid or
// changes nothing and says why (into `why`).
// A new item: `d` as given, with the next id (written back into d->id).
bool item_db_add(item_catalog *c, item_def *d, char *why, size_t why_size);
// A changed item, by d->id, which must exist.
bool item_db_update(item_catalog *c, const item_def *d, char *why, size_t why_size);
// Retires (true) or restores (false) an item.
bool item_db_retire(item_catalog *c, uint32_t id, bool retired, char *why, size_t why_size);
// Deletes for good; its id is never used again.
bool item_db_purge(item_catalog *c, uint32_t id, char *why, size_t why_size);

#endif

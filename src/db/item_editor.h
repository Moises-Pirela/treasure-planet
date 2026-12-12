// The item editor: the commands of treasure_items, the one way item definitions are
// added, changed and removed. Each command that changes something loads the
// database, makes the change, checks the whole catalogue still keeps its rules,
// and saves (item_db.h); a command that fails changes nothing.
//
//   init                       an empty database
//   seed                       the starter catalogue (items whose keys exist already are left alone)
//   list [--type T] [--tier N] [--find TEXT] [--all | --retired]
//   show ITEM
//   add KEY --name NAME --type T --tier N --value V [--slot S] [--stack N] [--makes ITEM] [--text TEXT] [--bound]
//   edit ITEM [--key KEY] [--name NAME] [--type T] [--tier N] [--value V] [--slot S] [--stack N]
//             [--makes ITEM] [--text TEXT] [--bound | --unbound]
//   remove ITEM                retire: no longer handed out; players keep what they hold
//   restore ITEM               undo a remove
//   purge ITEM --yes           delete for good (the id is never reused)
//   check                      load and check everything
//   help
//
// ITEM is an id or a key. Types: gear, consumable, material, recipe, trade_good.
// Slots (gear only): head, chest, legs, weapon, trinket.
#ifndef TP_ITEM_EDITOR_H
#define TP_ITEM_EDITOR_H

#include <stdbool.h>
#include <stdio.h>

// One command against the database at `path`: argv[0] is the command. Returns 0
// when it was done, 1 when it could not be, 2 when it was not understood.
int item_editor_run(const char *path, int argc, const char *const *argv, FILE *out, FILE *err);
// Commands one to a line from `in` until its end or "quit", words split as a shell
// would (quotes keep spaces in a name). The prompt goes to `out` when `prompt`.
// Returns the number of commands that failed.
int item_editor_shell(const char *path, FILE *in, FILE *out, FILE *err, bool prompt);
void item_editor_usage(FILE *out);

#endif

// The item editor: adds, changes and removes the item definitions in the item
// database that the server loads (src/db/item_db.h). The database is the server's
// alone; nothing of it ships with the client.
//   treasure_items [--db FILE] COMMAND [ARGUMENTS]     one command
//   treasure_items [--db FILE]                         a shell: one command a line
// FILE defaults to items.db. `treasure_items help` lists the commands.
#include "../db/item_db.h"
#include "../db/item_editor.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#define is_terminal(f) _isatty(_fileno(f))
#else
#include <unistd.h>
#define is_terminal(f) isatty(fileno(f))
#endif

int main(int argc, char **argv) {
    const char *path = ITEM_DB_DEFAULT_PATH;
    int first = 1;
    if (argc >= 3 && !strcmp(argv[1], "--db")) {
        path = argv[2];
        first = 3;
    } else if (argc >= 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        fputs("usage: treasure_items [--db FILE] [COMMAND [ARGUMENTS]]\n"
              "With no command, reads commands one to a line. FILE defaults to " ITEM_DB_DEFAULT_PATH ".\n", stdout);
        item_editor_usage(stdout);
        return 0;
    }
    if (first < argc) return item_editor_run(path, argc - first, (const char *const *)(argv + first), stdout, stderr);
    return item_editor_shell(path, stdin, stdout, stderr, is_terminal(stdin)) ? 1 : 0;
}

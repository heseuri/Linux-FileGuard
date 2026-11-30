#ifndef DATABASE_H
#define DATABASE_H

#include <sqlite3.h>
#include <stdio.h>

#include "hash.h"

int db_open(sqlite3 **db, const char *path);
int db_exec(sqlite3 *db, const char *sql);
int db_clear_files(sqlite3 *db, const char *root);
int db_find_hash(sqlite3 *db, const char *root, const char *name,
                 char hash[HASH_LEN]);
int db_set_hash(sqlite3 *db, const char *root, const char *name, const char *hash);
int db_add_event(sqlite3 *db, const char *root, const char *name,
                 const char *type, const char *risk,
                 const char *old_hash, const char *new_hash);
int db_print(sqlite3 *db, int files);
void print_safe(FILE *out, const char *value);

#endif

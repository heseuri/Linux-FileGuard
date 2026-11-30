#include "database.h"

#include <string.h>

static int db_error(sqlite3 *db)
{
    fprintf(stderr, "SQLite: %s\n", sqlite3_errmsg(db));
    return -1;
}

int db_exec(sqlite3 *db, const char *sql)
{
    return sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK ? 0 : db_error(db);
}

int db_open(sqlite3 **db, const char *path)
{
    if (sqlite3_open(path, db) != SQLITE_OK) {
        fprintf(stderr, "SQLite: %s\n", *db ? sqlite3_errmsg(*db) : "out of memory");
        return -1;
    }
    sqlite3_busy_timeout(*db, 5000);
    return db_exec(*db,
        "CREATE TABLE IF NOT EXISTS files ("
        "root TEXT NOT NULL, name TEXT NOT NULL, sha256 TEXT NOT NULL,"
        "PRIMARY KEY(root, name));"
        "CREATE TABLE IF NOT EXISTS events ("
        "id INTEGER PRIMARY KEY, time TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "root TEXT NOT NULL, name TEXT NOT NULL, type TEXT NOT NULL,"
        "risk TEXT NOT NULL, old_hash TEXT, new_hash TEXT);");
}

static int prepare(sqlite3 *db, sqlite3_stmt **stmt, const char *sql,
                   int count, const char *const values[])
{
    if (sqlite3_prepare_v2(db, sql, -1, stmt, NULL) != SQLITE_OK)
        return db_error(db);
    for (int i = 0; i < count; i++) {
        if (sqlite3_bind_text(*stmt, i + 1, values[i], -1, SQLITE_STATIC) != SQLITE_OK) {
            db_error(db);
            sqlite3_finalize(*stmt);
            return -1;
        }
    }
    return 0;
}

static int run(sqlite3 *db, const char *sql, int count, const char *const values[])
{
    sqlite3_stmt *stmt;
    if (prepare(db, &stmt, sql, count, values) < 0)
        return -1;
    int result = sqlite3_step(stmt) == SQLITE_DONE ? 0 : db_error(db);
    sqlite3_finalize(stmt);
    return result;
}

int db_clear_files(sqlite3 *db, const char *root)
{
    const char *values[] = {root};
    return run(db, "DELETE FROM files WHERE root = ?", 1, values);
}

int db_find_hash(sqlite3 *db, const char *root, const char *name,
                 char hash[HASH_LEN])
{
    const char *values[] = {root, name};
    sqlite3_stmt *stmt;
    if (prepare(db, &stmt, "SELECT sha256 FROM files WHERE root = ? AND name = ?",
                2, values) < 0)
        return -1;

    int result = sqlite3_step(stmt);
    if (result == SQLITE_ROW) {
        const unsigned char *value = sqlite3_column_text(stmt, 0);
        if (value && strlen((const char *)value) == HASH_LEN - 1) {
            memcpy(hash, value, HASH_LEN);
            result = 1;
        } else {
            fprintf(stderr, "Invalid SHA-256 value in database\n");
            result = -1;
        }
    } else {
        result = result == SQLITE_DONE ? 0 : db_error(db);
    }
    sqlite3_finalize(stmt);
    return result;
}

int db_set_hash(sqlite3 *db, const char *root, const char *name, const char *hash)
{
    const char *values[] = {root, name, hash};
    if (!hash)
        return run(db, "DELETE FROM files WHERE root = ? AND name = ?", 2, values);
    return run(db, "INSERT OR REPLACE INTO files VALUES (?, ?, ?)", 3, values);
}

int db_add_event(sqlite3 *db, const char *root, const char *name,
                 const char *type, const char *risk,
                 const char *old_hash, const char *new_hash)
{
    const char *values[] = {root, name, type, risk, old_hash, new_hash};
    return run(db,
        "INSERT INTO events(root,name,type,risk,old_hash,new_hash) VALUES(?,?,?,?,?,?)",
        6, values);
}

void print_safe(FILE *out, const char *value)
{
    if (!value) {
        fputc('-', out);
        return;
    }
    for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
        if (*p < 32 || *p == 127)
            fprintf(out, "\\x%02x", (unsigned int)*p);
        else if (*p == '\\')
            fputs("\\\\", out);
        else
            fputc(*p, out);
    }
}

int db_print(sqlite3 *db, int files)
{
    const char *sql = files ?
        "SELECT root,name,sha256 FROM files ORDER BY root,name" :
        "SELECT time,risk,type,root,name,old_hash,new_hash FROM events ORDER BY id";
    sqlite3_stmt *stmt;
    if (prepare(db, &stmt, sql, 0, NULL) < 0)
        return -1;

    puts(files ? "directory\tfile\tsha256" :
                 "time (UTC)\trisk\ttype\tdirectory\tfile\told_sha256\tnew_sha256");
    int result;
    while ((result = sqlite3_step(stmt)) == SQLITE_ROW) {
        for (int i = 0; i < sqlite3_column_count(stmt); i++) {
            if (i > 0)
                putchar('\t');
            print_safe(stdout, (const char *)sqlite3_column_text(stmt, i));
        }
        putchar('\n');
    }
    result = result == SQLITE_DONE ? 0 : db_error(db);
    sqlite3_finalize(stmt);
    return result;
}

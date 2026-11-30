#ifndef MONITOR_H
#define MONITOR_H

#include <sqlite3.h>

int monitor_run(sqlite3 *db, const char *root);

#endif

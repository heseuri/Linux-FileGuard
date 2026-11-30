#ifndef HASH_H
#define HASH_H

#define HASH_LEN 65

enum hash_result {
    HASH_OK,
    HASH_SKIP,   /* Missing or not a regular file. */
    HASH_ERROR
};

enum hash_result hash_file(int dir_fd, const char *name, char hex[HASH_LEN]);

#endif

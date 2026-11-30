#include "database.h"
#include "monitor.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

struct settings {
    char watch[PATH_MAX];
    char database[PATH_MAX];
};

static void usage(FILE *out)
{
    fputs("Usage: fileguard [-c CONFIG] [-d DATABASE] watch [DIRECTORY]\n"
          "       fileguard [-c CONFIG] [-d DATABASE] logs|files\n", out);
}

static char *trim(char *text)
{
    const char *spaces = " \t\r\n";
    text += strspn(text, spaces);
    size_t length = strlen(text);
    while (length && strchr(spaces, text[length - 1]))
        text[--length] = '\0';
    return text;
}

static int set_path(char dest[PATH_MAX], const char *value)
{
    if (!*value || strlen(value) >= PATH_MAX)
        return -1;
    strcpy(dest, value);
    return 0;
}

static int load_settings(struct settings *settings, const char *path, int required)
{
    FILE *file = fopen(path, "r");
    if (!file) {
        if (!required && errno == ENOENT)
            return 0;
        perror("Open configuration");
        return -1;
    }

    char *line = NULL;
    size_t size = 0;
    unsigned int number = 0;
    int result = 0;
    while (getline(&line, &size, file) != -1) {
        number++;
        char *key = trim(line);
        if (!*key || *key == '#')
            continue;
        char *equals = strchr(key, '=');
        if (equals) {
            *equals = '\0';
            key = trim(key);
            char *value = trim(equals + 1);
            if ((strcmp(key, "watch_path") == 0 && set_path(settings->watch, value) == 0) ||
                (strcmp(key, "db_path") == 0 && set_path(settings->database, value) == 0))
                continue;
        }
        fprintf(stderr, "Invalid configuration at line %u\n", number);
        result = -1;
        break;
    }
    if (ferror(file)) {
        perror("Read configuration");
        result = -1;
    }
    free(line);
    fclose(file);
    return result;
}

static int check_db_location(const char *path, const char *root)
{
    char parent[PATH_MAX], resolved[PATH_MAX];
    strcpy(parent, path);
    char *slash = strrchr(parent, '/');
    if (!slash)
        strcpy(parent, ".");
    else
        slash[slash == parent ? 1 : 0] = '\0';

    if (!realpath(parent, resolved)) {
        perror("Resolve database directory");
        return -1;
    }
    struct stat db_info;
    if (lstat(path, &db_info) == 0 &&
        (!S_ISREG(db_info.st_mode) || db_info.st_nlink != 1)) {
        fputs("Database must be a regular file with a single link\n", stderr);
        return -1;
    }
    struct stat parent_info, root_info;
    if (stat(resolved, &parent_info) == -1 || stat(root, &root_info) == -1) {
        perror("Check directories");
        return -1;
    }
    if (parent_info.st_dev == root_info.st_dev && parent_info.st_ino == root_info.st_ino) {
        fputs("Place the database outside the watched directory\n", stderr);
        return -1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    struct settings settings = {"test_files", "data/security.db"};
    const char *config = "config/settings.conf";
    const char *database = NULL;
    int config_required = 0;
    int option;
    while ((option = getopt(argc, argv, "+c:d:h")) != -1) {
        switch (option) {
        case 'c':
            config = optarg;
            config_required = 1;
            break;
        case 'd':
            database = optarg;
            break;
        case 'h':
            usage(stdout);
            return EXIT_SUCCESS;
        default:
            usage(stderr);
            return EXIT_FAILURE;
        }
    }

    if (optind >= argc) {
        usage(stderr);
        return EXIT_FAILURE;
    }
    const char *command = argv[optind++];
    int watch = strcmp(command, "watch") == 0;
    int files = strcmp(command, "files") == 0;
    if ((!watch && !files && strcmp(command, "logs") != 0) ||
        argc - optind > watch) {
        usage(stderr);
        return EXIT_FAILURE;
    }

    if (load_settings(&settings, config, config_required) < 0)
        return EXIT_FAILURE;
    if (database && set_path(settings.database, database) < 0) {
        fputs("Invalid database path\n", stderr);
        return EXIT_FAILURE;
    }

    char root[PATH_MAX];
    if (watch) {
        const char *path = optind < argc ? argv[optind] : settings.watch;
        if (!realpath(path, root)) {
            perror("Resolve watch directory");
            return EXIT_FAILURE;
        }
        struct stat info;
        if (stat(root, &info) == -1 || !S_ISDIR(info.st_mode)) {
            fputs("Watch path must be a directory\n", stderr);
            return EXIT_FAILURE;
        }
        if (check_db_location(settings.database, root) < 0)
            return EXIT_FAILURE;
    }

    sqlite3 *db = NULL;
    int result = db_open(&db, settings.database);
    if (result == 0)
        result = watch ? monitor_run(db, root) : db_print(db, files);
    sqlite3_close(db);
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

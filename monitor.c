#include "monitor.h"
#include "database.h"

#include <dirent.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <string.h>
#include <sys/file.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

static volatile sig_atomic_t stopping;

static void stop_monitor(int signal_number)
{
    (void)signal_number;
    stopping = 1;
}

static int install_signals(void)
{
    struct sigaction action = {.sa_handler = stop_monitor};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) == -1 ||
        sigaction(SIGTERM, &action, NULL) == -1) {
        perror("sigaction");
        return -1;
    }
    return 0;
}

static int commit_or_rollback(sqlite3 *db, int result)
{
    if (result == 0 && db_exec(db, "COMMIT") == 0)
        return 0;
    db_exec(db, "ROLLBACK");
    return -1;
}

static void hash_warning(const char *name)
{
    fputs("[WARN] Could not calculate SHA-256 for ", stderr);
    print_safe(stderr, name);
    fputc('\n', stderr);
}

static int scan_files(sqlite3 *db, DIR *directory, const char *root)
{
    if (db_exec(db, "BEGIN IMMEDIATE") < 0)
        return -1;
    int result = db_clear_files(db, root);
    while (result == 0 && !stopping) {
        errno = 0;
        struct dirent *entry = readdir(directory);
        if (!entry) {
            if (errno != 0) {
                perror("readdir");
                result = -1;
            }
            break;
        }
        char hash[HASH_LEN];
        enum hash_result status = hash_file(dirfd(directory), entry->d_name, hash);
        if (status == HASH_OK)
            result = db_set_hash(db, root, entry->d_name, hash);
        else if (status == HASH_ERROR)
            hash_warning(entry->d_name);
    }
    if (stopping) {
        db_exec(db, "ROLLBACK");
        return 0;
    }
    return commit_or_rollback(db, result);
}

static int track_file(sqlite3 *db, int dir_fd, const char *root,
                      const struct inotify_event *event)
{
    char before[HASH_LEN], after[HASH_LEN];
    int found = db_find_hash(db, root, event->name, before);
    if (found < 0)
        return -1;

    enum hash_result status = HASH_SKIP;
    if (!(event->mask & (IN_DELETE | IN_MOVED_FROM)))
        status = hash_file(dir_fd, event->name, after);
    if (status == HASH_ERROR) {
        hash_warning(event->name);
        return 0;
    }
    if ((status == HASH_SKIP && !found) ||
        (status == HASH_OK && found && strcmp(before, after) == 0))
        return 0;

    const char *type = "MODIFIED";
    const char *risk = "MEDIUM";
    const char *new_hash = after;
    if (status == HASH_SKIP) {
        type = "DELETED";
        risk = "HIGH";
        new_hash = NULL;
    } else if (!found) {
        type = "CREATED";
        risk = "LOW";
    }

    if (db_exec(db, "BEGIN IMMEDIATE") < 0)
        return -1;
    int result = db_set_hash(db, root, event->name, new_hash);
    if (result == 0)
        result = db_add_event(db, root, event->name, type, risk,
                              found ? before : NULL, new_hash);
    if (commit_or_rollback(db, result) < 0)
        return -1;

    printf("[%s] %s ", risk, type);
    print_safe(stdout, event->name);
    putchar('\n');
    fflush(stdout);
    return 0;
}

static int read_events(sqlite3 *db, int notify_fd, int dir_fd, const char *root)
{
    _Alignas(struct inotify_event) char buffer[16384];
    struct pollfd ready = {.fd = notify_fd, .events = POLLIN};

    while (!stopping) {
        int available = poll(&ready, 1, 250);
        if (available == 0) {
            struct stat info;
            if (fstat(dir_fd, &info) == -1) {
                perror("fstat watch directory");
                return -1;
            }
            /* An open directory can delay IN_DELETE_SELF until it is closed. */
            if (info.st_nlink == 0) {
                fputs("[HIGH] Watched directory is no longer available\n", stderr);
                return -1;
            }
            continue;
        }
        if (available < 0 && errno == EINTR)
            continue;
        if (available < 0) {
            perror("poll");
            return -1;
        }
        if (!(ready.revents & POLLIN)) {
            fputs("[HIGH] Cannot read inotify events\n", stderr);
            return -1;
        }
        ssize_t count = read(notify_fd, buffer, sizeof buffer);
        if (count < 0 && (errno == EINTR || errno == EAGAIN))
            continue;
        if (count <= 0) {
            perror("read inotify");
            return -1;
        }

        for (size_t offset = 0; offset < (size_t)count && !stopping;) {
            const struct inotify_event *event =
                (const struct inotify_event *)(buffer + offset);
            offset += sizeof *event + event->len;
            if (event->mask & IN_Q_OVERFLOW) {
                fputs("[HIGH] inotify queue overflow. Restart to rescan files.\n", stderr);
                return -1;
            }
            if (event->mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_UNMOUNT | IN_IGNORED)) {
                fputs("[HIGH] Watched directory is no longer available\n", stderr);
                return -1;
            }
            if (event->len && !(event->mask & IN_ISDIR) &&
                track_file(db, dir_fd, root, event) < 0)
                return -1;
        }
    }
    return 0;
}

int monitor_run(sqlite3 *db, const char *root)
{
    if (install_signals() < 0)
        return -1;
    DIR *directory = opendir(root);
    if (!directory) {
        perror("opendir");
        return -1;
    }

    int result = -1;
    int notify_fd = -1;
    int dir_fd = dirfd(directory);
    if (flock(dir_fd, LOCK_EX | LOCK_NB) == -1) {
        perror("Lock watch directory");
        goto done;
    }
    notify_fd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (notify_fd == -1) {
        perror("inotify_init1");
        goto done;
    }

    /* Watch the same directory opened for hashing, even if its path is replaced. */
    char dir_link[64];
    snprintf(dir_link, sizeof dir_link, "/proc/self/fd/%d", dir_fd);
    unsigned int mask = IN_CREATE | IN_CLOSE_WRITE | IN_DELETE | IN_MOVED_FROM |
                        IN_MOVED_TO | IN_MOVE_SELF | IN_DELETE_SELF | IN_ONLYDIR;
    if (inotify_add_watch(notify_fd, dir_link, mask) == -1) {
        perror("inotify_add_watch");
        goto done;
    }

    result = scan_files(db, directory, root);
    if (result == 0 && !stopping) {
        fputs("Watching ", stdout);
        print_safe(stdout, root);
        puts(" (Ctrl+C to stop)");
        fflush(stdout);
        result = read_events(db, notify_fd, dir_fd, root);
        if (result == 0)
            puts("Monitoring stopped");
    }

done:
    if (notify_fd != -1)
        close(notify_fd);
    closedir(directory);
    return result;
}

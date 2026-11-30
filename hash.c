#include "hash.h"

#include <errno.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

enum hash_result hash_file(int dir_fd, const char *name, char hex[HASH_LEN])
{
    struct stat info;
    if (fstatat(dir_fd, name, &info, AT_SYMLINK_NOFOLLOW) == -1)
        return errno == ENOENT ? HASH_SKIP : HASH_ERROR;
    if (!S_ISREG(info.st_mode))
        return HASH_SKIP;

    int fd = openat(dir_fd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd == -1)
        return errno == ENOENT || errno == ELOOP ? HASH_SKIP : HASH_ERROR;

    enum hash_result result = HASH_ERROR;
    EVP_MD_CTX *ctx = NULL;
    unsigned char buffer[8192], digest[32];
    unsigned int length;
    ssize_t count;

    if (fstat(fd, &info) == -1)
        goto done;
    if (!S_ISREG(info.st_mode)) {
        result = HASH_SKIP;
        goto done;
    }
    ctx = EVP_MD_CTX_new();
    if (!ctx || EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) != 1)
        goto done;

    for (;;) {
        count = read(fd, buffer, sizeof buffer);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            break;
        if (EVP_DigestUpdate(ctx, buffer, (size_t)count) != 1)
            goto done;
    }
    if (count < 0 || EVP_DigestFinal_ex(ctx, digest, &length) != 1 ||
        length != sizeof digest)
        goto done;

    for (size_t i = 0; i < sizeof digest; i++)
        snprintf(hex + i * 2, 3, "%02x", (unsigned int)digest[i]);
    result = HASH_OK;

done:
    EVP_MD_CTX_free(ctx);
    close(fd);
    return result;
}

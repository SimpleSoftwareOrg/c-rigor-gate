#include "system_path.h"

#include "limits.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

typedef struct {
    const char *name;
    const char *root;
} alias_t;

static char g_sysroot[PROMISE_PATH_MAX];
static char g_compiler[PROMISE_PATH_MAX];
static char g_last[PROMISE_PATH_MAX];
static char g_real[PROMISE_PATH_MAX];
static bool g_last_known;

static bool keep_root(char *root, const char *path, size_t length)
{
    while (length > 1U && path[length - 1U] == '/') {
        length--;
    }
    if (length == 0U || length >= PROMISE_PATH_MAX) {
        return false;
    }
    memcpy(root, path, length);
    root[length] = '\0';
    return true;
}

/* `tree/bin/clang-19` stands in the folder `tree`. */
static size_t compiler_folder(const char *compiler)
{
    const char *binary = strrchr(compiler, '/');
    size_t length = binary == NULL ? 0U : (size_t)(binary - compiler);
    return length > 4U && memcmp(compiler + length - 4U, "/bin", 4U) == 0 ? length - 4U : 0U;
}

bool system_path_set(const char *sysroot, const char *compiler)
{
    g_last[0] = '\0';
    g_last_known = false;
    g_compiler[0] = '\0';
    size_t folder = compiler_folder(compiler);
    return keep_root(g_sysroot, sysroot, strlen(sysroot)) && (folder == 0U || keep_root(g_compiler, compiler, folder));
}

static bool is_file(const char *root, const char *rest)
{
    struct stat entry;
    int written = snprintf(g_real, sizeof g_real, "%s/%s", root, rest);
    return root[0] != '\0' && strstr(rest, "..") == NULL && written > 0 && (size_t)written < sizeof g_real && stat(g_real, &entry) == 0 &&
           S_ISREG(entry.st_mode);
}

static bool below(const char *root, const char *path)
{
    size_t length = strlen(root);
    return length > 0U && strncmp(path, root, length) == 0 && path[length] == '/' && is_file(root, path + length + 1U);
}

/* A build may keep the tools in another folder than this run: the names of rules/grade_promises.bzl, and the folders of Buck2. */
static bool below_alias(const char *path)
{
    const alias_t aliases[] = {
        {"/sysroot/", g_sysroot}, {"/llvm/", g_compiler}, {"/__sysroot__/tree/", g_sysroot}, {"/__llvm__/tree/", g_compiler}
    };
    for (size_t idx = 0U; idx < sizeof aliases / sizeof aliases[0]; idx++) {
        const char *place = strstr(path, aliases[idx].name);
        bool begins = idx >= 2U || place == path;
        if (place != NULL && begins && is_file(aliases[idx].root, place + strlen(aliases[idx].name))) {
            return true;
        }
    }
    return false;
}

bool system_path_known(const char *path)
{
    if (strcmp(path, g_last) != 0) {
        g_last_known = below(g_sysroot, path) || below(g_compiler, path) || below_alias(path);
        (void)snprintf(g_last, sizeof g_last, "%s", path);
    }
    return g_last_known;
}

bool system_path_real(const char *path, char real[PROMISE_PATH_MAX])
{
    g_last[0] = '\0';
    g_last_known = false;
    if (!system_path_known(path)) {
        return false;
    }
    memcpy(real, g_real, sizeof g_real);
    return true;
}

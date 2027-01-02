#include "system_text.h"

#include "guard.h"
#include "hash.h"
#include "header_pragmas.h"
#include "limits.h"
#include "system_path.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { HEADERS_MAX = 256, PARTS_SLOTS = 1U << 17, LEVELS_MAX = 64, DIGEST_BYTES = 65 };

/* How a text may have been read: a product may ask for more of a header before it includes it, and an optimising compiler gets bodies. */
typedef struct {
    const char *standard;
    const char *define;
    const char *level;
} way_t;

static const way_t g_ways[] = {
    {"-std=c17", "-D_GATE_PLAIN", "-O2"},     {"-std=c17", "-D_POSIX_C_SOURCE=200809L", "-O2"}, {"-std=c17", "-D_GNU_SOURCE", "-O2"},
    {"-std=c17", "-D_DEFAULT_SOURCE", "-O2"}, {"-std=c17", "-D_XOPEN_SOURCE=700", "-O2"},       {"-std=c17", "-ffreestanding", "-O2"},
    {"-std=gnu17", "-D_GATE_PLAIN", "-O2"},   {"-std=gnu17", "-D_GNU_SOURCE", "-O2"},           {"-std=c17", "-D_GATE_PLAIN", "-O0"},
    {"-std=c17", "-D_POSIX_C_SOURCE=200809L", "-O0"}, {"-std=c17", "-D_GNU_SOURCE", "-O0"},     {"-std=c17", "-D_DEFAULT_SOURCE", "-O0"},
    {"-std=c17", "-D_XOPEN_SOURCE=700", "-O0"}, {"-std=gnu17", "-D_GATE_PLAIN", "-O0"},         {"-std=gnu17", "-D_GNU_SOURCE", "-O0"}
};

static char g_names[HEADERS_MAX][PROMISE_PATH_MAX];
static uint32_t g_name_count;
/* The digest of the path and of the words of each part of a header that ends at a marker. */
static char g_parts[PARTS_SLOTS][DIGEST_BYTES];
static uint32_t g_part_count;
static char g_words[PROMISE_INPUT_LIMIT_BYTES];
static char g_include[HEADERS_MAX * 64U];
static char g_file[PROMISE_INPUT_LIMIT_BYTES + 1U];
static char g_stderr[PROMISE_STDERR_LIMIT_BYTES];

static bool blank(char sign)
{
    return sign == ' ' || sign == '\t' || sign == '\r' || sign == '\n' || sign == '\f' || sign == '\v';
}

static bool word_sign(char sign)
{
    return (sign >= 'a' && sign <= 'z') || (sign >= 'A' && sign <= 'Z') || (sign >= '0' && sign <= '9') || sign == '_';
}

size_t system_text_line_end(const char *text, size_t length, size_t pos)
{
    while (pos < length && text[pos] != '\n') {
        pos += text[pos] == '\\' && pos + 1U < length ? 2U : 1U;
    }
    return pos;
}

bool system_text_marker_at(const char *text, size_t length, size_t pos)
{
    while (pos < length && text[pos] != '\n' && blank(text[pos])) {
        pos++;
    }
    if (pos >= length || text[pos] != '#') {
        return false;
    }
    do {
        pos++;
    } while (pos < length && (text[pos] == ' ' || text[pos] == '\t'));
    return pos < length && text[pos] >= '0' && text[pos] <= '9';
}

bool system_text_marker(const char *text, size_t end, size_t pos, system_marker_t *marker)
{
    memset(marker, 0, sizeof *marker);
    size_t written = 0U;
    while (pos < end && text[pos] != '"') {
        pos++;
    }
    for (pos++; pos < end && text[pos] != '"'; pos++) {
        pos += text[pos] == '\\' && pos + 1U < end ? 1U : 0U;
        if (written + 1U >= sizeof marker->path) {
            return false;
        }
        marker->path[written++] = text[pos];
    }
    for (pos++; pos < end; pos++) {
        marker->enters = marker->enters || text[pos] == '1';
        marker->leaves = marker->leaves || text[pos] == '2';
        marker->system = marker->system || text[pos] == '3';
    }
    return written > 0U;
}

/* `/tools/usr/include/x86_64-linux-gnu/sys/stat.h` is `sys/stat.h`: by this name the compiler finds the same file again. */
static const char *include_name(const char *path)
{
    static const char folder[] = "/include/";
    static const char machine[] = "x86_64-linux-gnu/";
    const char *name = NULL;
    for (const char *place = strstr(path, folder); place != NULL; place = strstr(place + 1, folder)) {
        name = place + sizeof folder - 1U;
    }
    bool deeper = name != NULL && strncmp(name, machine, sizeof machine - 1U) == 0;
    return deeper ? name + sizeof machine - 1U : name;
}

static bool learn_name(const char *path, const char **error)
{
    const char *name = include_name(path);
    if (name == NULL || name[0] == '\0' || strpbrk(name, ">\"\\\n") != NULL) {
        return true;
    }
    for (uint32_t idx = 0U; idx < g_name_count; idx++) {
        if (strcmp(g_names[idx], name) == 0) {
            return true;
        }
    }
    if (g_name_count >= (uint32_t)HEADERS_MAX) {
        *error = "too many headers of the C library";
        return false;
    }
    (void)snprintf(g_names[g_name_count++], PROMISE_PATH_MAX, "%s", name);
    return true;
}

static bool learn_names(const char *text, size_t length, const char **error)
{
    bool levels[LEVELS_MAX] = {false};
    uint32_t depth = 0U;
    static system_marker_t marker;
    for (size_t pos = 0U; pos < length; pos = system_text_line_end(text, length, pos) + 1U) {
        if (!system_text_marker_at(text, length, pos) || !system_text_marker(text, system_text_line_end(text, length, pos), pos, &marker)) {
            continue;
        }
        if (marker.enters && depth + 1U < (uint32_t)LEVELS_MAX) {
            bool first = !levels[depth];
            levels[++depth] = marker.system;
            if (first && marker.system && system_path_known(marker.path) && !learn_name(marker.path, error)) {
                return false;
            }
        } else if (marker.leaves && depth > 0U) {
            depth--;
        }
    }
    return true;
}

static size_t quoted_end(const char *text, size_t length, size_t pos)
{
    char quote = text[pos++];
    while (pos < length && text[pos] != quote && text[pos] != '\n') {
        pos += text[pos] == '\\' && pos + 1U < length ? 2U : 1U;
    }
    return pos < length ? pos + 1U : length;
}

bool system_text_word(const char *text, size_t length, size_t *pos, size_t *begin)
{
    *begin = *pos;
    bool line = *pos == 0U || text[*pos - 1U] == '\n';
    while (*pos < length && (!line || !system_text_marker_at(text, length, *pos)) && blank(text[*pos])) {
        line = text[(*pos)++] == '\n';
    }
    if (*pos >= length || (line && system_text_marker_at(text, length, *pos))) {
        return false;
    }
    *begin = *pos;
    if (text[*pos] == '"' || text[*pos] == '\'') {
        *pos = quoted_end(text, length, *pos);
        return true;
    }
    bool word = word_sign(text[(*pos)++]);
    while (word && *pos < length && word_sign(text[*pos])) {
        (*pos)++;
    }
    return true;
}

static bool put_word(size_t *written, const char *word, size_t length)
{
    if (length + 1U > sizeof g_words - *written) {
        return false;
    }
    memcpy(g_words + *written, word, length);
    *written += length;
    g_words[(*written)++] = '\0';
    return true;
}

static bool begins_line(const char *text, size_t pos)
{
    while (pos > 0U && (text[pos - 1U] == ' ' || text[pos - 1U] == '\t')) {
        pos--;
    }
    return pos == 0U || text[pos - 1U] == '\n';
}

/* Two blanks or a new line instead of one blank are the same part, another word is another one. Only the end of a directive counts too. */
static bool put_words(size_t *written, const char *text, size_t length, size_t *pos)
{
    size_t begin = 0U;
    size_t stop = 0U;
    while (system_text_word(text, length, pos, &begin)) {
        if (stop != 0U && begin >= stop && !put_word(written, "\n", 1U)) {
            return false;
        }
        stop = begin >= stop ? 0U : stop;
        stop = text[begin] == '#' && begins_line(text, begin) ? system_text_line_end(text, length, begin) : stop;
        if (!put_word(written, text + begin, *pos - begin)) {
            return false;
        }
    }
    return stop == 0U || put_word(written, "\n", 1U);
}

static bool part_digest(const char *path, const char *text, size_t length, char digest[DIGEST_BYTES])
{
    size_t written = 0U;
    size_t pos = 0U;
    if (!put_word(&written, path, strlen(path)) || !put_words(&written, text, length, &pos)) {
        return false;
    }
    promise_sha256_hex((const unsigned char *)g_words, written, digest);
    return true;
}

/* The words of a header with the words of every header inside it, and where each of them begins and ends. */
static bool put_marker(size_t *written, const char *text, size_t end, size_t pos)
{
    static char real[PROMISE_PATH_MAX];
    static system_marker_t marker;
    bool named = system_text_marker(text, end, pos, &marker);
    char flags[] = {named ? 'f' : 'n', marker.enters ? '1' : '0', marker.leaves ? '2' : '0', marker.system ? '3' : '0'};
    const char *path = named && system_path_real(marker.path, real) ? real : marker.path;
    return put_word(written, flags, sizeof flags) && put_word(written, path, strlen(path));
}

static bool whole_digest(const char *path, const char *text, size_t length, char digest[DIGEST_BYTES])
{
    size_t written = 0U;
    bool valid = put_word(&written, "whole", 5U) && put_word(&written, path, strlen(path));
    for (size_t pos = 0U; valid && pos < length;) {
        valid = put_words(&written, text, length, &pos);
        if (!valid || pos >= length) {
            break;
        }
        size_t end = system_text_line_end(text, length, pos);
        valid = put_marker(&written, text, end, pos);
        pos = end + 1U;
    }
    promise_sha256_hex((const unsigned char *)g_words, written, digest);
    return valid;
}

static uint32_t part_slot(const char digest[DIGEST_BYTES])
{
    uint32_t slot = 0U;
    for (uint32_t idx = 0U; idx < 8U; idx++) {
        slot = slot * 31U + (uint32_t)(unsigned char)digest[idx];
    }
    slot %= (uint32_t)PARTS_SLOTS;
    while (g_parts[slot][0] != '\0' && strcmp(g_parts[slot], digest) != 0) {
        slot = (slot + 1U) % (uint32_t)PARTS_SLOTS;
    }
    return slot;
}

typedef bool (*digest_t)(const char *path, const char *text, size_t length, char digest[DIGEST_BYTES]);

static bool add_part(digest_t make, const char *path, const char *text, size_t length, const char **error)
{
    static char real[PROMISE_PATH_MAX];
    char digest[DIGEST_BYTES];
    if (!system_path_real(path, real)) {
        return true;
    }
    if (g_part_count >= (uint32_t)PARTS_SLOTS / 2U || !make(real, text, length, digest)) {
        *error = "the headers of the C library are too long";
        return false;
    }
    uint32_t slot = part_slot(digest);
    g_part_count += g_parts[slot][0] == '\0' ? 1U : 0U;
    memcpy(g_parts[slot], digest, sizeof digest);
    return true;
}

static bool add_whole(const char *path, const char *text, size_t length, size_t pos, const char **error)
{
    header_region_t region = header_region(text, length, pos);
    const char *begin = text + region.begin;
    bool useful = region.directives && header_pragmas_balanced(begin, region.end - region.begin);
    return !useful || add_part(whole_digest, path, begin, region.end - region.begin, error);
}

static bool read_headers(const char *text, size_t length, const char **error)
{
    static system_marker_t marker;
    for (size_t pos = 0U; pos < length; pos = system_text_line_end(text, length, pos) + 1U) {
        size_t end = system_text_line_end(text, length, pos);
        if (!system_text_marker_at(text, length, pos) || !system_text_marker(text, end, pos, &marker) || !marker.system || end >= length) {
            continue;
        }
        bool part = !system_text_marker_at(text, length, end + 1U);
        if ((part && !add_part(part_digest, marker.path, text + end + 1U, length - end - 1U, error)) ||
            (marker.enters && !add_whole(marker.path, text, length, pos, error))) {
            return false;
        }
    }
    return true;
}

static bool write_include(char path[PROMISE_PATH_MAX], const char **error)
{
    size_t written = 0U;
    for (uint32_t idx = 0U; idx < g_name_count; idx++) {
        int more = snprintf(g_include + written, sizeof g_include - written, "#include <%s>\n", g_names[idx]);
        if (more < 0 || (size_t)more >= sizeof g_include - written) {
            *error = "the names of the headers of the C library are too long";
            return false;
        }
        written += (size_t)more;
    }
    return promise_write_temp_file(g_include, written, path, error);
}

/* A header that may not be included by itself makes the compiler fail; what it read before counts. */
static bool read_way(const promise_opts_t *opts, const char *path, uint32_t way, const char **error)
{
    static char root[PROMISE_PATH_MAX + 16U];
    (void)snprintf(root, sizeof root, "--sysroot=%s", opts->sysroot);
    const way_t *how = &g_ways[way];
    char *argv[] = {(char *)opts->cpp_path, root, (char *)how->standard, (char *)how->level, (char *)"-w", (char *)how->define,
                    (char *)"-E", (char *)"-x", (char *)"c", (char *)path, NULL};
    int exit_code = -1;
    size_t length = 0U;
    promise_call_status_t status =
        promise_cbmc_run_args(opts->cpp_path, argv, opts->cbmc_env, &exit_code, &length, true, error, g_stderr, sizeof g_stderr);
    return status == PROMISE_CALL_OK && read_headers(promise_stdout_buf(), length, error);
}

/* Every part behind a marker for a header is one of a header, and so is each header with a pragma as a whole. */
static bool all_known(const char *text, size_t length)
{
    static system_marker_t marker;
    for (size_t pos = 0U; pos < length; pos = system_text_line_end(text, length, pos) + 1U) {
        size_t end = system_text_line_end(text, length, pos);
        bool system = system_text_marker_at(text, length, pos) && system_text_marker(text, end, pos, &marker) && marker.system;
        if (!system || end >= length || !system_path_known(marker.path)) {
            continue;
        }
        if (!system_text_known(marker.path, text + end + 1U, length - end - 1U) ||
            (marker.enters && !system_text_whole(marker.path, text, length, pos))) {
            return false;
        }
    }
    return true;
}

/* A declaration that several headers share stands in the first of them, so each file is read with its own order. */
static bool load_headers(const promise_opts_t *opts, size_t length, const char **error)
{
    static char path[PROMISE_PATH_MAX];
    if (g_name_count == 0U || all_known(g_file, length)) {
        return true;
    }
    if (!write_include(path, error)) {
        return false;
    }
    bool valid = true;
    for (uint32_t way = 0U; valid && way < sizeof g_ways / sizeof g_ways[0] && !all_known(g_file, length); way++) {
        valid = read_way(opts, path, way, error);
    }
    return unlink(path) == 0 && valid;
}

/* A file that is missing or too long gets its own message where it is read for the proof, and there is no verdict then. */
static bool learn_file(const promise_opts_t *opts, const char *path, const char **error)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return true;
    }
    size_t length = fread(g_file, 1U, sizeof g_file, file);
    bool valid = ferror(file) == 0;
    bool too_long = length > PROMISE_INPUT_LIMIT_BYTES;
    if (fclose(file) != 0 || !valid) {
        *error = "cannot read an input for its headers";
        return false;
    }
    g_name_count = 0U;
    return too_long || (learn_names(g_file, length, error) && load_headers(opts, length, error));
}

bool system_text_begin(const promise_opts_t *opts, const char *const *paths, uint32_t count, const char **error)
{
    for (uint32_t idx = 0U; idx < count; idx++) {
        if (!learn_file(opts, paths[idx], error)) {
            return false;
        }
    }
    return true;
}

bool system_text_known(const char *path, const char *text, size_t length)
{
    static char real[PROMISE_PATH_MAX];
    char digest[DIGEST_BYTES];
    size_t pos = 0U;
    size_t begin = 0U;
    if (!system_path_real(path, real)) {
        return false;
    }
    if (system_text_marker_at(text, length, 0U) || !system_text_word(text, length, &pos, &begin)) {
        return true;
    }
    return part_digest(real, text, length, digest) && g_parts[part_slot(digest)][0] != '\0';
}

bool system_text_whole(const char *path, const char *text, size_t length, size_t marker)
{
    static char real[PROMISE_PATH_MAX];
    char digest[DIGEST_BYTES];
    header_region_t region = header_region(text, length, marker);
    if (!region.directives) {
        return true;
    }
    return system_path_real(path, real) && whole_digest(real, text + region.begin, region.end - region.begin, digest) &&
           g_parts[part_slot(digest)][0] != '\0';
}

#include "system_regions.h"

#include "limits.h"
#include "system_path.h"
#include "system_text.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { LEVELS_MAX = 64 };

/* Where the words of a text stand. `body` says that the last closed brace ended a function. */
typedef struct {
    uint32_t depth;
    bool complete;
    bool called;
    bool named;
    bool body;
} place_t;

/* The markers that are read so far. */
typedef struct {
    bool levels[LEVELS_MAX];
    uint32_t depth;
} files_t;

typedef struct {
    const char *text;
    size_t length;
    size_t pos;
} text_place_t;

static char g_claimed[PROMISE_PATH_MAX];
static system_marker_t g_next;

static bool letter(char sign)
{
    return (sign >= 'a' && sign <= 'z') || (sign >= 'A' && sign <= 'Z') || sign == '_';
}

/* A name stands before the parameters of a function; these words stand before the brace of a record or of an enum. */
static bool plain_name(const char *word, size_t length)
{
    static const char *const others[] = {"__attribute", "__declspec", "typeof", "__typeof", "_Alignas", "alignas",
                                         "_BitInt",     "_ExtInt",    "_Atomic"};
    for (size_t idx = 0U; idx < sizeof others / sizeof others[0]; idx++) {
        size_t begins = strlen(others[idx]);
        if (length >= begins && memcmp(word, others[idx], begins) == 0) {
            return false;
        }
    }
    return letter(word[0]);
}

static void open_sign(place_t *place, char sign)
{
    if (place->depth == 0U) {
        place->body = sign == '{' && place->called;
        place->called = sign == '(' && place->named;
    }
    place->depth++;
    place->complete = false;
}

static void close_sign(place_t *place, char sign)
{
    place->depth -= place->depth > 0U ? 1U : 0U;
    if (place->depth == 0U) {
        place->complete = sign == '}' && place->body;
        place->called = place->called && sign == ')';
    }
}

static void move_place(place_t *place, const char *word, size_t length)
{
    char sign = word[0];
    if (sign == '(' || sign == '[' || sign == '{') {
        open_sign(place, sign);
    } else if (sign == ')' || sign == ']' || sign == '}') {
        close_sign(place, sign);
    } else if (place->depth == 0U) {
        place->complete = sign == ';';
        place->called = false;
    }
    place->named = plain_name(word, length);
}

static void move_over(place_t *place, const char *text, size_t length, size_t pos)
{
    size_t begin = 0U;
    while (system_text_word(text, length, &pos, &begin)) {
        if (text[begin] == '#') {
            pos = system_text_line_end(text, length, begin);
            continue;
        }
        move_place(place, text + begin, pos - begin);
    }
}

static bool enter_file(files_t *files, const system_marker_t *marker, const text_place_t *at)
{
    if (marker->enters && files->depth + 1U < (uint32_t)LEVELS_MAX) {
        files->levels[++files->depth] = marker->system && system_path_known(marker->path) &&
                                        system_text_whole(marker->path, at->text, at->length, at->pos);
    } else if (marker->leaves && files->depth > 0U) {
        files->depth--;
    }
    return files->levels[files->depth] && marker->system;
}

/* The place of the next marker that names a file, or the length of the text. */
static size_t next_marker(const char *text, size_t length, size_t pos, system_marker_t *marker)
{
    while (pos < length) {
        if (system_text_marker_at(text, length, pos) && system_text_marker(text, system_text_line_end(text, length, pos), pos, marker)) {
            return pos;
        }
        pos = system_text_line_end(text, length, pos) + 1U;
    }
    return length;
}

static size_t after_line(const char *text, size_t length, size_t pos)
{
    size_t end = system_text_line_end(text, length, pos);
    return end < length ? end + 1U : length;
}

/* Goes over the markers from `pos` for as long as their text comes from headers, and tells where that ends. */
static size_t region_end(const char *text, size_t length, size_t pos, files_t *files, place_t *place)
{
    static system_marker_t marker;
    while (pos < length) {
        files_t before = *files;
        size_t begin = after_line(text, length, pos);
        text_place_t at = {text, length, pos};
        (void)system_text_marker(text, system_text_line_end(text, length, pos), pos, &marker);
        if (!enter_file(files, &marker, &at) || !system_text_known(marker.path, text + begin, length - begin)) {
            *files = before;
            return pos;
        }
        move_over(place, text, length, begin);
        pos = next_marker(text, length, begin, &marker);
    }
    return length;
}

/* The flag 4 may only stand after a 3. */
static void take_flag(char *text, size_t end, size_t pos)
{
    for (size_t idx = end; idx > pos && text[idx - 1U] != '"'; idx--) {
        bool flag = text[idx - 1U] == '3' || text[idx - 1U] == '4';
        text[idx - 1U] = flag ? ' ' : text[idx - 1U];
    }
}

/* The compiler writes `# 1 "<built-in>" 3` with nothing behind it. */
static void note_claim(const system_marker_t *marker, const char *text, size_t end, size_t begin)
{
    size_t word = 0U;
    size_t pos = begin;
    if (marker->system && g_claimed[0] == '\0' && !system_path_known(marker->path) && system_text_word(text, end, &pos, &word)) {
        (void)snprintf(g_claimed, sizeof g_claimed, "%s", marker->path);
    }
}

/* One marker whose text belongs to the product. */
static size_t product_part(char *text, size_t length, size_t pos, files_t *files, place_t *place)
{
    static system_marker_t marker;
    size_t end = system_text_line_end(text, length, pos);
    size_t begin = after_line(text, length, pos);
    (void)system_text_marker(text, end, pos, &marker);
    text_place_t at = {text, length, pos};
    (void)enter_file(files, &marker, &at);
    take_flag(text, end, pos);
    move_over(place, text, length, begin);
    size_t next = next_marker(text, length, begin, &g_next);
    note_claim(&marker, text, next, begin);
    return next;
}

const char *system_regions_claimed(void)
{
    return g_claimed[0] == '\0' ? NULL : g_claimed;
}

void system_regions_settle(char *text, size_t length)
{
    files_t files = {{false}, 0U};
    place_t place = {0U, true, false, false, false};
    static system_marker_t marker;
    move_over(&place, text, length, 0U);
    size_t pos = next_marker(text, length, 0U, &marker);
    while (pos < length) {
        files_t ahead = files;
        place_t after = place;
        size_t end = place.complete ? region_end(text, length, pos, &ahead, &after) : pos;
        if (end > pos && after.complete) {
            files = ahead;
            place = after;
            pos = end;
        } else {
            pos = product_part(text, length, pos, &files, &place);
        }
    }
}

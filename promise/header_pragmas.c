#include "header_pragmas.h"

#include "system_text.h"

#include <stdint.h>
#include <string.h>

enum { PRAGMA_MAX = 64 };

/* What the pragmas so far leave behind. `other`: a pragma that this check does not know. */
typedef struct {
    uint32_t packs;
    uint32_t notes;
    bool packed;
    bool other;
} state_t;

static bool is_directive(const char *text, size_t length, size_t pos)
{
    while (pos < length && (text[pos] == ' ' || text[pos] == '\t')) {
        pos++;
    }
    return pos < length && text[pos] == '#';
}

header_region_t header_region(const char *text, size_t length, size_t marker)
{
    size_t end = system_text_line_end(text, length, marker);
    header_region_t region = {end < length ? end + 1U : length, length, false};
    uint32_t depth = 0U;
    for (size_t pos = region.begin; pos < length; pos = end + 1U) {
        static system_marker_t found;
        end = system_text_line_end(text, length, pos);
        if (!is_directive(text, length, pos)) {
            continue;
        }
        if (!system_text_marker_at(text, length, pos)) {
            region.directives = region.directives || depth == 0U;
        } else if (system_text_marker(text, end, pos, &found) && found.enters) {
            depth++;
        } else if (found.leaves && depth-- == 0U) {
            region.end = pos;
            return region;
        }
    }
    return region;
}

/* The words of a directive without blanks: `#pragmapack(push,2)`. */
static bool read_line(const char *text, size_t end, size_t pos, char line[PRAGMA_MAX])
{
    size_t begin = 0U;
    size_t written = 0U;
    while (system_text_word(text, end, &pos, &begin)) {
        if (written + (pos - begin) >= (size_t)PRAGMA_MAX) {
            return false;
        }
        memcpy(line + written, text + begin, pos - begin);
        written += pos - begin;
    }
    line[written] = '\0';
    return true;
}

static bool number_and_bracket(const char *text)
{
    size_t digits = strspn(text, "0123456789");
    return digits > 0U && strcmp(text + digits, ")") == 0;
}

static bool move_pack(state_t *state, const char *rest)
{
    if (strcmp(rest, "push)") == 0 || (strncmp(rest, "push,", 5U) == 0 && number_and_bracket(rest + 5))) {
        state->packs++;
        return true;
    }
    if (strcmp(rest, "pop)") == 0 && state->packs > 0U) {
        state->packs--;
        return true;
    }
    bool none = strcmp(rest, ")") == 0;
    state->packed = state->packs == 0U ? !none : state->packed;
    return none || number_and_bracket(rest);
}

/* Which warnings the compiler gives counts too: the gate compiles a product with its own ones. */
static bool move_notes(state_t *state, const char *rest)
{
    bool push = strcmp(rest, "push") == 0;
    bool pop = strcmp(rest, "pop") == 0;
    if (pop && state->notes > 0U) {
        state->notes--;
        return true;
    }
    state->notes += push ? 1U : 0U;
    return !pop && state->notes > 0U;
}

static bool move_state(state_t *state, const char *line)
{
    static const char pack[] = "#pragmapack(";
    static const char notes[] = "#pragmaclangdiagnostic";
    static const char others[] = "#pragmaGCCdiagnostic";
    if (strncmp(line, pack, sizeof pack - 1U) == 0) {
        return move_pack(state, line + sizeof pack - 1U);
    }
    if (strncmp(line, notes, sizeof notes - 1U) == 0) {
        return move_notes(state, line + sizeof notes - 1U);
    }
    return strncmp(line, others, sizeof others - 1U) == 0 && move_notes(state, line + sizeof others - 1U);
}

bool header_pragmas_balanced(const char *text, size_t length)
{
    state_t state = {0U, 0U, false, false};
    size_t end = 0U;
    for (size_t pos = 0U; pos < length && !state.other; pos = end + 1U) {
        char line[PRAGMA_MAX];
        end = system_text_line_end(text, length, pos);
        if (is_directive(text, length, pos) && !system_text_marker_at(text, length, pos)) {
            state.other = !read_line(text, end, pos, line) || !move_state(&state, line);
        }
    }
    return state.packs == 0U && state.notes == 0U && !state.packed && !state.other;
}

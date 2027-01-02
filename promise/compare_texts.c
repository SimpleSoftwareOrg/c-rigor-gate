#include "compare_texts.h"

#include "agree_tokens.h"
#include "agree_tree.h"
#include "every_word.h"
#include "open_values.h"
#include "refusal.h"
#include "text_marks.h"

#include <stdio.h>
#include <string.h>

static char g_unclear[2][PROMISE_REASON_MAX];
static bool g_outside;
static bool g_used;
static bool g_shared;

const char *compare_texts_unclear(bool newer_only)
{
    const char *older = newer_only || g_unclear[0][0] == '\0' ? NULL : g_unclear[0];
    return older != NULL ? older : g_unclear[1][0] == '\0' ? NULL : g_unclear[1];
}

bool compare_texts_outside(void)
{
    return g_outside;
}

static void note_unclear(bool newer)
{
    char *unclear = g_unclear[newer ? 1 : 0];
    const promise_refusal_t *refusal = promise_refusal();
    const char *file = strrchr(refusal->file, '/');
    if (!refusal->active) {
        return;
    }
    g_outside = g_outside || strcmp(refusal->rule, "own-words") == 0;
    (void)snprintf(unclear, sizeof g_unclear[0], "%.60s:%u: %.170s", file == NULL ? refusal->file : file + 1, refusal->line,
                   refusal->what);
}

void compare_texts_reset(void)
{
    g_used = false;
    g_shared = false;
    g_outside = false;
    memset(g_unclear, 0, sizeof g_unclear);
}

const char *compare_texts_model(size_t *length)
{
    *length = 0U;
    return g_used ? open_values_bodies(g_shared, length) : "";
}

static bool read_digest(const compare_side_t *side, const char *name, const char *part, text_meaning_t *meaning, const char **error)
{
    char function[PROMISE_NAME_MAX + 16U];
    bool tested = strcmp(part, "_run") == 0 || strcmp(part, "_draw") == 0;
    text_closure_t closure = {function, side->names, tested ? side->count : 0U, tested ? name : NULL};
    (void)snprintf(function, sizeof function, "%s%s", name, part);
    return text_closure_read(&closure, meaning, error);
}

static bool read_digests(const compare_side_t *side, compare_digests_t *digests, const char **error)
{
    if (!text_closure_begin(0U, error)) {
        return false;
    }
    for (uint32_t idx = 0U; idx < side->count; idx++) {
        const char *name = side->names[idx];
        if (!read_digest(side, name, "_run", &digests[idx].run, error) || !read_digest(side, name, "_draw", &digests[idx].draw, error) ||
            !read_digest(side, name, "_requires", &digests[idx].requires, error) ||
            !read_digest(side, name, "_ensures", &digests[idx].ensures, error)) {
            return false;
        }
    }
    return true;
}

bool compare_texts_read(const compare_opts_t *opts, compare_side_t *side, compare_digests_t *digests, const char **error)
{
    promise_opts_t compiler;
    memset(&compiler, 0, sizeof compiler);
    compiler.cpp_path = opts->cpp_path;
    compiler.cbmc_env = opts->cbmc_env;
    tree_input_t unit = {side->path, side->path};
    promise_agree_input_t input = {&unit, 1U, side->names, side->count, false};
    promised_names_t names = {side->names, side->count};
    promise_refusal_reset();
    if (!promise_agree_tokens(side->text, side->length, side->path, error) ||
        !every_word_check(side->text, side->length, side->path, &names, error) || !promise_agree_tree(&compiler, &input, error) ||
        !read_digests(side, digests, error)) {
        return false;
    }
    /* Such a text gets no answer. The prover reads it as it was written: with the numbers of the compiler in it, it may not read it at all. */
    bool refused = promise_refusal()->active;
    note_unclear(side->newer);
    g_used = g_used || text_marks_used();
    g_shared = g_shared || open_values_shared();
    return refused || text_patch_apply(0U, side->text, &side->length, side->capacity, error);
}

static void mark_changed(compare_entry_t *entry, const char *half)
{
    char before[PROMISE_REASON_MAX];
    memcpy(before, entry->reason, sizeof before);
    (void)snprintf(entry->reason, sizeof entry->reason, "the text of %s is not the same%s%.200s", half, before[0] == '\0' ? "" : "; ",
                   before);
    if (entry->verdict != CMP_WEAKENED) {
        entry->verdict = CMP_WEAKENED;
        entry->property[0] = '\0';
        entry->stronger = CMP_STRONGER_NONE;
        (void)snprintf(entry->failed, sizeof entry->failed, "%s", half);
    }
}

static bool another(const text_meaning_t *before, const text_meaning_t *after)
{
    return strcmp(before->digest, after->digest) != 0;
}

bool compare_texts_same(const compare_digests_t *before, const compare_digests_t *after)
{
    bool open = before->requires.open || before->ensures.open;
    return open && !another(&before->requires, &after->requires) && !another(&before->ensures, &after->ensures);
}

void compare_texts_judge(const compare_digests_t *before, const compare_digests_t *after, compare_entry_t *entry)
{
    if (another(&before->run, &after->run)) {
        mark_changed(entry, "run");
    }
    if (another(&before->draw, &after->draw)) {
        mark_changed(entry, "draw");
    }
}

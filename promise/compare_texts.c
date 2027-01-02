#include "compare_texts.h"

#include "agree_tokens.h"
#include "agree_tree.h"
#include "text_patch.h"
#include "refusal.h"
#include "text_closure.h"

#include <stdio.h>
#include <string.h>

static char g_unclear[PROMISE_REASON_MAX];

const char *compare_texts_unclear(void)
{
    return g_unclear[0] == '\0' ? NULL : g_unclear;
}

static void note_unclear(void)
{
    const promise_refusal_t *refusal = promise_refusal();
    const char *file = strrchr(refusal->file, '/');
    if (!refusal->active || g_unclear[0] != '\0') {
        return;
    }
    (void)snprintf(g_unclear, sizeof g_unclear, "%.60s:%u: %.170s", file == NULL ? refusal->file : file + 1, refusal->line,
                   refusal->what);
}

static bool read_digests(const compare_side_t *side, compare_digests_t *digests, const char **error)
{
    char name[PROMISE_NAME_MAX + 8U];
    text_closure_t closure = {0U, name, side->names, side->count};
    for (uint32_t idx = 0U; idx < side->count; idx++) {
        (void)snprintf(name, sizeof name, "%s_run", side->names[idx]);
        if (!text_closure_digest(&closure, digests[idx].run, error)) {
            return false;
        }
        (void)snprintf(name, sizeof name, "%s_draw", side->names[idx]);
        if (!text_closure_digest(&closure, digests[idx].draw, error)) {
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
    promise_refusal_reset();
    if (!promise_agree_tokens(side->text, side->length, side->path, error) || !promise_agree_tree(&compiler, &input, error) ||
        !read_digests(side, digests, error)) {
        return false;
    }
    note_unclear();
    return text_patch_apply(0U, side->text, &side->length, side->capacity, error);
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

void compare_texts_judge(const compare_digests_t *before, const compare_digests_t *after, compare_entry_t *entry)
{
    if (strcmp(before->run, after->run) != 0) {
        mark_changed(entry, "run");
    }
    if (strcmp(before->draw, after->draw) != 0) {
        mark_changed(entry, "draw");
    }
}

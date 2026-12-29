#define _POSIX_C_SOURCE 200809L

#include "objection_state.h"

#include "bundle_snapshot.h"
#include "clone_gate.h"
#include "declared_cell.h"
#include "directory.h"
#include "file_io.h"
#include "files.h"
#include "gate_checkout.h"
#include "gate_files.h"
#include "json_write.h"
#include "promise_files.h"
#include "realpath.h"
#include "sha256.h"
#include "witness_files.h"
#include "work_directory.h"
#include "grade_end.h"

#include <fcntl.h>
#include <string.h>
#include <unistd.h>

static bool write_small_file(const struct grading *grading, const char *path, struct text data)
{
    return file_write_atomic(grading->arena, path, data, grading->failure);
}

bool objection_work_open(struct objection_state *state)
{
    struct grading *grading = state->grading;
    if (!work_directory_seal(grading) || !gate_checkout_find(grading) || !work_directory_open(grading) ||
        !grade_end_begin(grading) || !work_directory_clear(grading)) {
        return false;
    }
    state->tree_open = true;
    const char *work = grading->work;
    const char *inputs = directory_join(grading->arena, work, text_of("inputs"));
    const char *gitfacts = directory_join(grading->arena, work, text_of("gitfacts"));
    const char *approvals = directory_join(grading->arena, work, text_of("approvals.resolved.json"));
    const char *task_path = directory_join(grading->arena, work, text_of("objection-task.toml"));
    bool made = files_make_directory(grading->arena, inputs, grading->failure) &&
                files_make_directory(grading->arena, gitfacts, grading->failure) &&
                write_small_file(grading, task_path, text_of("id = \"objection\"\n")) &&
                write_small_file(grading, approvals, text_of("{\"approvals\":[],\"schema\":1}\n"));
    grading->sources.task = task_path;
    return made;
}

bool objection_bind_witness(struct objection_state *state)
{
    struct grading *grading = state->grading;
    struct copied_file place = {state->request.witness, grading_path(grading, "inputs/witness")};
    struct json_value *digest = NULL;
    if (!bundle_snapshot_witness(&grading->command->context, place, &grading->witness, &digest)) {
        return false;
    }
    state->witness_digest = digest->kind == JSON_STRING ? digest->string : text_of("");
    grading->options.witness = place.destination;
    return true;
}

static bool set_given_files(struct grading *grading)
{
    struct text *names = arena_allocate(grading->arena, 2 * sizeof *names);
    names[0] = text_of("product.toml");
    names[1] = text_of("policy.toml");
    text_set_build(grading->arena, names, 2, &grading->given);
    return true;
}

bool objection_prepare_product(struct objection_state *state)
{
    struct grading *grading = state->grading;
    const char *product = state->request.product;
    if (product == NULL) {
        return grading_refuse(grading, "a product.toml is required", text_of(""));
    }
    grading->sources.product = product;
    const char *policy = grading_beside_product(grading, "policy.toml");
    if (!file_is_regular(policy)) {
        return grading_refuse(grading, "cannot find policy.toml beside product.toml", text_of(""));
    }
    return set_given_files(grading) && product_load(&grading->command->context, product, &grading->product) &&
           witness_files_check(grading);
}

static bool choose_merge_base(struct objection_state *state, struct git *git, struct text *merge_base)
{
    if (state->request.base == NULL) {
        return grading_refuse(state->grading, "a base commit is required", text_of(""));
    }
    struct text base;
    return git_resolve_commit(git, state->request.base, &base) &&
           git_merge_base(git, base, state->grading->head, merge_base);
}

bool objection_clone_resolve(struct objection_state *state)
{
    struct grading *grading = state->grading;
    if (!clone_repository(grading)) {
        return false;
    }
    struct git git = grading_git(grading, grading_path(grading, "src"));
    if (!git_resolve_commit(&git, grading->options.head, &grading->head)) {
        return false;
    }
    struct text merge_base;
    if (!choose_merge_base(state, &git, &merge_base) || !declared_cell_choose(grading, &git)) {
        return false;
    }
    grading->base = merge_base;
    return true;
}

bool objection_read_promise(struct objection_state *state)
{
    struct grading *grading = state->grading;
    struct git git = grading_git(grading, grading_path(grading, "src"));
    struct promise_base_check check = {.merge_base = grading->base, .head = grading->head, .path = state->objection.path};
    if (!promise_files_base_source(&git, &check)) {
        return false;
    }
    state->promise_source = check.source;
    return true;
}

bool objection_hash_input(struct objection_state *state)
{
    struct text canonical;
    if (!json_canonical_bytes(state->grading->arena, state->objection.given, &canonical, state->grading->failure)) {
        return false;
    }
    state->input_hash = sha256_text(state->grading->arena, canonical);
    return true;
}

bool objection_make_nonce(char *nonce, size_t capacity)
{
    static const char hex[] = "0123456789abcdef";
    unsigned char raw[16];
    int descriptor = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (descriptor < 0 || read(descriptor, raw, sizeof raw) != (ssize_t)sizeof raw) {
        if (descriptor >= 0) {
            close(descriptor);
        }
        return false;
    }
    close(descriptor);
    if (capacity < sizeof raw * 2 + 1) {
        return false;
    }
    for (size_t i = 0; i < sizeof raw; i++) {
        nonce[i * 2] = hex[raw[i] >> 4];
        nonce[i * 2 + 1] = hex[raw[i] & 15];
    }
    nonce[sizeof raw * 2] = '\0';
    return true;
}

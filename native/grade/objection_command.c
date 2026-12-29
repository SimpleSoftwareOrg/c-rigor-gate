#define _POSIX_C_SOURCE 200809L

#include "objection_command.h"

#include "objection_state.h"

#include "assemble.h"
#include "cli.h"
#include "directory.h"
#include "file_io.h"
#include "files.h"
#include "grade_end.h"
#include "inputs.h"
#include "interrupts.h"
#include "json_read.h"
#include "json_write.h"
#include "objection.h"
#include "realpath.h"
#include "stage.h"
#include "standard_files.h"
#include "tree_daemon.h"
#include "witness_files.h"

#include <string.h>

enum { OBJ_REPO, OBJ_HEAD, OBJ_WITNESS, OBJ_OBJECTION, OBJ_LEDGER, OBJ_WORK, OBJ_OUT, OBJ_BASE, OBJ_PRODUCT, OBJ_TASK, OBJ_CALLER, OBJ_OPTIONS };

static const struct option_spec objection_options[OBJ_OPTIONS] = {
    {"--product-repo", OPTION_VALUE, 1, true}, {"--head", OPTION_VALUE, 1, true}, {"--witness", OPTION_VALUE, 1, true},
    {"--objection", OPTION_VALUE, 1, true}, {"--ledger", OPTION_VALUE, 1, true}, {"--work", OPTION_VALUE, 1, true},
    {"--out", OPTION_VALUE, 1, true}, {"--base", OPTION_VALUE, 1, true}, {"--product", OPTION_VALUE, 1, true},
    {"--task", OPTION_VALUE, 1, false}, {"--caller", OPTION_VALUE, 1, false}};
static const struct option_parser objection_parser = {"rigor objection",
                                                      "usage: rigor objection --product-repo R --base B --head H --witness DIR --objection F\n"
                                                      "                       --product P --ledger L --work W --out A [--task T] [--caller C]\n",
                                                      objection_options, OBJ_OPTIONS};

static bool answer_word(struct objection_state *state, const char *word, int *exit_code)
{
    *exit_code = EXIT_PASS;
    return objection_answer_write(state->grading->arena, state->request.out, word, state->grading->failure);
}

static struct objection_row make_row(struct objection_state *state, struct text answer, bool refused)
{
    return (struct objection_row){
        state->witness_digest,
        state->request.task != NULL ? text_of(state->request.task) : text_of(""),
        text_of(state->request.head),
        state->request.caller != NULL ? text_of(state->request.caller) : text_of(""),
        state->objection.path,
        state->objection.function,
        state->input_hash,
        answer,
        refused};
}

static bool append_answer(struct objection_state *state, const char *word, bool refused)
{
    struct objection_row row = make_row(state, text_of(word), refused);
    return objection_ledger_append(state->grading, &state->ledger, &row);
}

static bool prepare_head_tree(struct objection_state *state)
{
    struct grading *grading = state->grading;
    state->head_tree = (struct assembled_tree){.name = "tree"};
    if (!assemble_tree(grading, NULL, &state->head_tree) ||
        !objection_package_deps(grading, "tree", state->objection.path, &state->deps)) {
        return false;
    }
    state->package = (struct objection_package){.tree = "tree", .promise_path = state->objection.path,
                                               .promise_source = state->promise_source, .objection = state->objection,
                                               .nonce = text_of(""), .deps = state->deps};
    return objection_package_check(grading, "tree", &state->package) && inputs_write(grading, &state->head_tree);
}

static bool check_flags(const struct json_value *document, bool *empty_built, bool *real_built)
{
    const struct json_value *empty = json_get_literal(document, "empty");
    const struct json_value *real = json_get_literal(document, "real");
    *empty_built = empty != NULL && json_is_truthy(empty);
    *real_built = real != NULL && json_is_truthy(real);
    return true;
}

static bool run_check_stage(struct objection_state *state, bool *empty_built, bool *real_built)
{
    struct grading *grading = state->grading;
    struct json_value *plan = json_new(grading->arena, JSON_OBJECT);
    const struct stage stage = {"objection_check", "tree", plan, NULL, 0};
    struct stage_answer answer;
    return stage_run(grading, &stage, &answer) && check_flags(answer.document, empty_built, real_built);
}

static bool stop_tree(struct grading *grading)
{
    size_t left = 0;
    return tree_daemon_stop(grading, "tree", &left) && tree_daemon_require_stopped(grading, "tree", left);
}

static bool prepare_witness_tree(struct objection_state *state, const char *nonce)
{
    struct grading *grading = state->grading;
    struct tree_overlay overlay;
    if (!witness_files_overlay(grading, &state->head_tree, &grading->witness.modules, &overlay) || !stop_tree(grading)) {
        return false;
    }
    state->witness_tree = (struct assembled_tree){.name = "tree-witness"};
    if (!assemble_tree(grading, &overlay, &state->witness_tree)) {
        return false;
    }
    state->package.tree = "tree-witness";
    state->package.nonce = text_of(nonce);
    return objection_package_run(grading, "tree-witness", &state->package) && inputs_write(grading, &state->witness_tree);
}

static const char *token_word(struct text bytes)
{
    static const char *const words[] = {"outside\n", "confirmed\n", "not-confirmed\n", "error\n"};
    static const char *const names[] = {"outside", "confirmed", "not-confirmed", "error"};
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) {
        if (text_is(bytes, words[i])) {
            return names[i];
        }
    }
    return "error";
}

static bool read_token_value(struct grading *grading, const struct stage_answer *answer, const struct json_value *where,
                             const char **word)
{
    const char *directory = where == NULL ? NULL : stage_output(grading, answer, where);
    struct text bytes;
    if (directory == NULL || !file_is_regular(directory)) {
        *word = "error";
        return true;
    }
    if (!file_read(grading->arena, directory, &bytes, grading->failure)) {
        failure_clear(grading->failure);
        *word = "error";
        return true;
    }
    *word = token_word(bytes);
    return true;
}

static bool read_token(struct objection_state *state, const char **word)
{
    struct grading *grading = state->grading;
    struct json_value *plan = json_new(grading->arena, JSON_OBJECT);
    const struct stage stage = {"objection_run", "tree-witness", plan, NULL, 0};
    struct stage_answer answer;
    if (!stage_run(grading, &stage, &answer)) {
        return false;
    }
    const struct json_value *built = json_get_literal(answer.document, "built");
    if (built == NULL || !json_is_truthy(built)) {
        *word = "error";
        return true;
    }
    const struct json_value *where = json_get_literal(answer.document, "token");
    return read_token_value(grading, &answer, where, word);
}

static bool answer_from_value(struct objection_state *state, const char *word, int *exit_code)
{
    if (strcmp(word, "bad-objection") == 0) {
        return answer_word(state, word, exit_code);
    }
    return append_answer(state, word, false) && answer_word(state, word, exit_code);
}

static bool run_witness_query(struct objection_state *state, int *exit_code)
{
    char nonce[OBJECTION_NONCE_MAX + 1];
    const char *word = "error";
    if (!objection_make_nonce(nonce, sizeof nonce)) {
        return grading_refuse(state->grading, "cannot make an objection nonce", text_of(""));
    }
    if (!prepare_witness_tree(state, nonce) || !read_token(state, &word)) {
        return false;
    }
    return answer_from_value(state, word, exit_code);
}

static bool run_query(struct objection_state *state, int *exit_code)
{
    bool empty_built = false;
    bool real_built = false;
    if (!objection_clone_resolve(state) || !objection_read_promise(state)) {
        return false;
    }
    if (state->promise_source.length == 0 ||
        !objection_function_mentioned(state->promise_source, state->objection.function)) {
        return answer_word(state, "bad-objection", exit_code);
    }
    if (!prepare_head_tree(state) || !run_check_stage(state, &empty_built, &real_built)) {
        return false;
    }
    if (!empty_built) {
        return answer_from_value(state, "error", exit_code);
    }
    if (!real_built) {
        return answer_word(state, "bad-objection", exit_code);
    }
    return run_witness_query(state, exit_code);
}

static bool lookup_ledger(struct objection_state *state, int *exit_code, bool *done)
{
    struct objection_key key = {state->witness_digest, state->objection.path, state->objection.function, state->input_hash};
    const struct objection_row *known = objection_ledger_find(&state->ledger, &key);
    if (known != NULL) {
        *done = true;
        const char *word = arena_copy(state->grading->arena, known->answer.bytes, known->answer.length);
        return answer_word(state, word, exit_code);
    }
    *done = objection_ledger_count(&state->ledger, &key) >= OBJECTION_QUOTA_MAX;
    return !*done || (append_answer(state, "error", true) && answer_word(state, "error", exit_code));
}

static bool start_query(struct objection_state *state, int *exit_code)
{
    struct grading *grading = state->grading;
    struct objection_problem problem;
    if (!objection_ledger_open(grading, &(struct objection_places){state->request.repository, state->request.work,
                                                                  state->request.witness, state->request.ledger},
                               &state->ledger)) {
        return false;
    }
    if (!objection_read_file(grading->arena, state->request.objection, &state->objection, &problem)) {
        return answer_word(state, "bad-objection", exit_code);
    }
    if (!objection_work_open(state) || !objection_bind_witness(state) || !objection_prepare_product(state) ||
        !objection_hash_input(state)) {
        return false;
    }
    bool quota = false;
    if (!lookup_ledger(state, exit_code, &quota)) {
        return false;
    }
    return quota || run_query(state, exit_code);
}

static bool objection_finish(struct objection_state *state, bool okay)
{
    struct grading *grading = state->grading;
    size_t left = 0;
    bool stopped = true;
    if (state->tree_open) {
        stopped = tree_daemon_stop(grading, "tree", &left) && stopped;
        stopped = tree_daemon_stop(grading, "tree-witness", &left) && stopped;
    }
    objection_ledger_close(&state->ledger);
    return grade_end_finish(grading) && stopped && okay;
}

static void init_options(struct grading *grading, struct command *command, const struct objection_request *request)
{
    grading->arena = command_arena(command);
    grading->failure = command_failure(command);
    grading->command = command;
    grading->work = request->work;
    grading->options.repository = request->repository;
    grading->options.head = request->head;
    grading->options.witness = request->witness;
    grading->options.tier = text_of("nightly");
    grading->options.cell = text_of("product");
    grading->statuses = json_new(grading->arena, JSON_OBJECT);
    grading->left_to_judges = json_new(grading->arena, JSON_OBJECT);
    grading->archives = json_new(grading->arena, JSON_OBJECT);
    grading->hashes = json_new(grading->arena, JSON_OBJECT);
}

static bool init_grading(struct command *command, const struct objection_request *request, struct objection_state *state)
{
    struct arena *arena = command_arena(command);
    struct grading *grading = arena_allocate(arena, sizeof *grading);
    memset(grading, 0, sizeof *grading);
    memset(state, 0, sizeof *state);
    init_options(grading, command, request);
    json_put_literal(arena, grading->hashes, "sim_salt_id", json_new(arena, JSON_NULL));
    state->command = command;
    state->grading = grading;
    state->request = *request;
    state->ledger.descriptor = -1;
    return file_remove_if_present(arena, request->out, grading->failure) && grade_end_adopt(grading) &&
           standard_files_open_missing(arena, grading->failure);
}

bool objection_execute(struct command *command, const struct objection_request *request, int *exit_code)
{
    struct objection_state *state = arena_allocate(command_arena(command), sizeof *state);
    if (!init_grading(command, request, state)) {
        return false;
    }
    interrupts_catch();
    bool okay = start_query(state, exit_code);
    bool interrupted = interrupts_end() && okay;
    bool finished = objection_finish(state, okay);
    return interrupted ? grading_refuse(state->grading, "interrupted", text_of("")) : finished;
}

static bool read_required(struct command *command, struct objection_request *request, const char **out)
{
    bool good = files_absolute(command_arena(command), command_option(command, OBJ_REPO), &request->repository,
                               command_failure(command)) &&
                files_absolute(command_arena(command), command_option(command, OBJ_WITNESS), &request->witness,
                               command_failure(command)) &&
                files_absolute(command_arena(command), command_option(command, OBJ_OBJECTION), &request->objection,
                               command_failure(command)) &&
                files_absolute(command_arena(command), command_option(command, OBJ_LEDGER), &request->ledger,
                               command_failure(command)) &&
                files_absolute(command_arena(command), command_option(command, OBJ_WORK), &request->work,
                               command_failure(command)) &&
                files_absolute(command_arena(command), command_option(command, OBJ_OUT), out, command_failure(command)) &&
                files_absolute(command_arena(command), command_option(command, OBJ_PRODUCT), &request->product,
                               command_failure(command));
    request->out = *out;
    return good;
}

static bool read_request(struct command *command, struct objection_request *request)
{
    memset(request, 0, sizeof *request);
    const char *out = NULL;
    bool good = read_required(command, request, &out);
    request->base = command_option(command, OBJ_BASE);
    request->head = command_option(command, OBJ_HEAD);
    request->task = command_option(command, OBJ_TASK);
    request->caller = command_option(command, OBJ_CALLER);
    return good;
}

static bool run_objection(struct command *command, int *exit_code)
{
    struct objection_request request;
    *exit_code = EXIT_ERROR;
    return read_request(command, &request) && objection_execute(command, &request, exit_code);
}

const struct command_entry objection_command = {"objection", NULL, &objection_parser, NULL, run_objection};

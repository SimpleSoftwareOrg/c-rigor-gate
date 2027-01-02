#include "promise_weaker.h"

#include "json_read.h"

struct proof_state {
    const struct promise_file *file;
    struct text *seen;
    size_t seen_count;
    int worst;
};

static void emit_not_proved(struct judge_context *context, const struct promise_file *file, const char *reason,
                            struct text function)
{
    struct json_value *finding = promise_base_finding(context, "promise-not-proved", SEVERITY_ERROR, file);
    json_put_literal(context->arena, finding, "reason", json_literal(context->arena, reason));
    if (function.length > 0) {
        json_put_literal(context->arena, finding, "function", json_string(context->arena, function));
    }
}

static void copy_optional(struct arena *arena, struct json_value *finding, const struct json_value *entry,
                          const char *key)
{
    struct json_value *value = json_get_literal(entry, key);
    if (value != NULL) {
        json_put_literal(arena, finding, key, value);
    }
}

static void emit_word_error(struct judge_context *context, const struct promise_file *file, const char *word,
                            const struct json_value *entry)
{
    struct json_value *finding = promise_base_finding(context, "promise-not-proved", SEVERITY_ERROR, file);
    const struct json_value *name = json_get_literal(entry, "name");
    json_put_literal(context->arena, finding, "function", json_string(context->arena, name->string));
    json_put_literal(context->arena, finding, "word", json_literal(context->arena, word));
    copy_optional(context->arena, finding, entry, "given");
    copy_optional(context->arena, finding, entry, "got");
    copy_optional(context->arena, finding, entry, "property");
    copy_optional(context->arena, finding, entry, "reason");
}

static void emit_prove_weakened(struct judge_context *context, const struct promise_file *file, struct text name)
{
    struct json_value *finding = promise_base_finding(context, "promise-weakened",
                                                      promise_severity_for(context, file, name), file);
    json_put_literal(context->arena, finding, "function", json_string(context->arena, name));
    json_put_literal(context->arena, finding, "half", json_literal(context->arena, "prove"));
    promise_put_scope(context, finding, file, name);
}

static bool parse_proof_bytes(struct judge_context *context, const struct promise_file *file,
                              const struct json_value *proof, struct json_value **document)
{
    const struct json_value *bytes = json_get_literal(proof, "bytes");
    if (!promise_is_non_empty_string(bytes)) {
        emit_not_proved(context, file, "damaged-result", text_of(""));
        return false;
    }
    struct failure local_failure;
    failure_clear(&local_failure);
    if (!json_parse(context->arena, bytes->string, document, &local_failure) || (*document)->kind != JSON_OBJECT) {
        emit_not_proved(context, file, "damaged-result", text_of(""));
        return false;
    }
    return true;
}

static bool check_proof_path(struct judge_context *context, const struct promise_file *file,
                             const struct json_value *proof)
{
    const struct json_value *path = json_get_literal(proof, "path");
    if (!promise_is_non_empty_string(path) || !text_equal(path->string, file->path)) {
        emit_not_proved(context, file, "other-file", text_of(""));
        return false;
    }
    return true;
}

static bool check_proof_hashes(struct judge_context *context, const struct promise_file *file,
                               const struct json_value *proof)
{
    const struct json_value *prove = json_get_literal(proof, "prove_sha256");
    const struct json_value *test = json_get_literal(proof, "test_sha256");
    if (!promise_is_sha256(prove) || !promise_is_sha256(test) ||
        !text_equal(prove->string, file->new_text_sha256) ||
        !text_equal(test->string, file->new_test_sha256)) {
        emit_not_proved(context, file, "sha256-mismatch", text_of(""));
        return false;
    }
    return true;
}

static bool check_proof_bound(struct judge_context *context, const struct promise_file *file,
                              const struct json_value *proof)
{
    const struct json_value *unwind = json_get_literal(proof, "unwind");
    if (!promise_is_non_negative(unwind) || unwind->integer != file->new_unwind) {
        emit_not_proved(context, file, "unwind-mismatch", text_of(""));
        return false;
    }
    return true;
}

static bool check_proof_binding(struct judge_context *context, const struct promise_file *file,
                                const struct json_value *entry)
{
    const struct json_value *proof = json_get_literal(entry, "proof");
    if (proof == NULL || proof->kind == JSON_NULL) {
        emit_not_proved(context, file, "missing-result", text_of(""));
        return false;
    }
    if (proof->kind != JSON_OBJECT) {
        emit_not_proved(context, file, "damaged-result", text_of(""));
        return false;
    }
    return check_proof_path(context, file, proof) && check_proof_hashes(context, file, proof) &&
           check_proof_bound(context, file, proof);
}

static bool check_proof_document_bound(struct judge_context *context, const struct promise_file *file,
                                       const struct json_value *document)
{
    const struct json_value *bounds = json_get_literal(document, "bounds");
    if (bounds == NULL || bounds->kind != JSON_OBJECT) {
        emit_not_proved(context, file, "unwind-mismatch", text_of(""));
        return false;
    }
    const struct json_value *arch = json_get_literal(bounds, "arch");
    const struct json_value *unwind = json_get_literal(bounds, "unwind");
    if (arch == NULL || !json_is_string(arch, "x86_64") || !promise_is_non_negative(unwind) ||
        unwind->integer != file->new_unwind) {
        emit_not_proved(context, file, "unwind-mismatch", text_of(""));
        return false;
    }
    return true;
}

static bool proof_word_known(struct text word)
{
    return text_is(word, "proved") || text_is(word, "violated") || text_is(word, "bounded") ||
           text_is(word, "vacuous") || text_is(word, "refused");
}

static int proof_word_rank(struct text word)
{
    if (text_is(word, "violated")) {
        return 3;
    }
    if (text_is(word, "bounded")) {
        return 2;
    }
    if (text_is(word, "vacuous")) {
        return 1;
    }
    if (text_is(word, "proved")) {
        return 0;
    }
    return -1;
}

static bool check_proof_schema(struct judge_context *context, const struct promise_file *file,
                               const struct json_value *document)
{
    const struct json_value *schema = json_get_literal(document, "schema");
    if (schema == NULL || schema->kind != JSON_STRING ||
        (!text_is(schema->string, "promise-proof/1") && !text_is(schema->string, "promise-proof/2"))) {
        emit_not_proved(context, file, "wrong-schema", text_of(""));
        return false;
    }
    return true;
}

static bool check_proof_header(struct judge_context *context, const struct promise_file *file,
                               const struct json_value *document)
{
    const struct json_value *promises = json_get_literal(document, "promises");
    const struct json_value *verdict = json_get_literal(document, "verdict");
    if (promises == NULL || promises->kind != JSON_ARRAY || !promise_is_non_empty_string(verdict)) {
        emit_not_proved(context, file, "damaged-result", text_of(""));
        return false;
    }
    if (!proof_word_known(verdict->string)) {
        emit_not_proved(context, file, "unknown-verdict", text_of(""));
        return false;
    }
    return check_proof_document_bound(context, file, document);
}

struct proof_sources {
    const struct json_value *value;
    size_t count;
};

static bool emit_damaged(struct judge_context *context, const struct promise_file *file)
{
    emit_not_proved(context, file, "damaged-result", text_of(""));
    return false;
}

static bool manifest_source_ok(const struct json_value *item)
{
    if (item == NULL || item->kind != JSON_OBJECT) {
        return false;
    }
    const struct json_value *path = json_get_literal(item, "path");
    const struct json_value *sha = json_get_literal(item, "sha256");
    const struct json_value *text = json_get_literal(item, "preprocessed_sha256");
    return promise_is_non_empty_string(path) && promise_is_sha256(sha) && promise_is_sha256(text);
}

static bool read_manifest_sources(struct judge_context *context, const struct promise_file *file,
                                  const struct json_value *entry, struct proof_sources *out)
{
    const struct json_value *value = json_get_literal(entry, "sources");
    out->value = value;
    out->count = 0;
    if (value == NULL) {
        return true;
    }
    if (value->kind != JSON_ARRAY) {
        return emit_damaged(context, file);
    }
    for (size_t index = 0; index < value->count; index++) {
        if (!manifest_source_ok(value->items[index])) {
            return emit_damaged(context, file);
        }
    }
    out->count = value->count;
    return true;
}

static bool read_source_item(const struct json_value *item, struct text *path, struct text *sha)
{
    if (item == NULL || item->kind != JSON_OBJECT) {
        return false;
    }
    const struct json_value *path_value = json_get_literal(item, "path");
    const struct json_value *sha_value = json_get_literal(item, "preprocessed_sha256");
    if (!promise_is_non_empty_string(path_value) || !promise_is_sha256(sha_value)) {
        return false;
    }
    *path = path_value->string;
    *sha = sha_value->string;
    return true;
}

static bool source_matches(struct judge_context *context, const struct promise_file *file,
                           const struct json_value *proof_item, const struct json_value *manifest_item)
{
    struct text path;
    struct text sha;
    if (!read_source_item(proof_item, &path, &sha)) {
        return emit_damaged(context, file);
    }
    const struct json_value *manifest_path = json_get_literal(manifest_item, "path");
    const struct json_value *manifest_sha = json_get_literal(manifest_item, "preprocessed_sha256");
    if (!text_equal(path, manifest_path->string)) {
        return emit_damaged(context, file);
    }
    if (!text_equal(sha, manifest_sha->string)) {
        emit_not_proved(context, file, "sha256-mismatch", text_of(""));
        return false;
    }
    return true;
}

static bool proof_sources_match(struct judge_context *context, const struct promise_file *file,
                                const struct json_value *proof_sources, const struct json_value *manifest_sources)
{
    if (proof_sources == NULL || proof_sources->kind != JSON_ARRAY || manifest_sources == NULL) {
        return emit_damaged(context, file);
    }
    if (proof_sources->count != manifest_sources->count) {
        return emit_damaged(context, file);
    }
    for (size_t index = 0; index < proof_sources->count; index++) {
        if (!source_matches(context, file, proof_sources->items[index], manifest_sources->items[index])) {
            return false;
        }
    }
    return true;
}

static bool check_proof_sources(struct judge_context *context, const struct promise_file *file,
                                const struct json_value *entry, const struct json_value *document)
{
    struct proof_sources manifest;
    if (!read_manifest_sources(context, file, entry, &manifest)) {
        return false;
    }
    const struct json_value *schema = json_get_literal(document, "schema");
    if (schema != NULL && json_is_string(schema, "promise-proof/1")) {
        if (manifest.count == 0) {
            return true;
        }
        emit_not_proved(context, file, "wrong-schema", text_of(""));
        return false;
    }
    return proof_sources_match(context, file, json_get_literal(document, "sources"), manifest.value);
}

static bool check_proof_document(struct judge_context *context, const struct promise_file *file,
                                 const struct json_value *entry, const struct json_value *document)
{
    return check_proof_schema(context, file, document) && check_proof_header(context, file, document) &&
           check_proof_sources(context, file, entry, document);
}

struct proof_item {
    const struct json_value *entry;
    struct text name;
    struct text verdict;
};

static bool proof_seen(const struct proof_state *state, struct text name)
{
    for (size_t i = 0; i < state->seen_count; i++) {
        if (text_equal(state->seen[i], name)) {
            return true;
        }
    }
    return false;
}

static void proof_emit_item(struct judge_context *context, const struct promise_file *file,
                            const struct proof_item *item)
{
    if (text_is(item->verdict, "proved")) {
        promise_emit_word_info(context, file, "proved", item->name);
    } else if (text_is(item->verdict, "violated")) {
        emit_word_error(context, file, "violated", item->entry);
    } else if (text_is(item->verdict, "bounded")) {
        emit_word_error(context, file, "bounded", item->entry);
    } else if (text_is(item->verdict, "vacuous")) {
        emit_word_error(context, file, "vacuous", item->entry);
    }
}

static bool proof_read_item(struct judge_context *context, struct proof_state *state, const struct json_value *item,
                            struct proof_item *read)
{
    if (item->kind != JSON_OBJECT) {
        emit_not_proved(context, state->file, "damaged-result", text_of(""));
        return false;
    }
    const struct json_value *name = json_get_literal(item, "name");
    const struct json_value *verdict = json_get_literal(item, "verdict");
    if (!promise_is_non_empty_string(name) || !promise_is_non_empty_string(verdict)) {
        emit_not_proved(context, state->file, "damaged-result", text_of(""));
        return false;
    }
    if (proof_seen(state, name->string)) {
        emit_not_proved(context, state->file, "duplicate-promise", name->string);
        return false;
    }
    read->entry = item;
    read->name = name->string;
    read->verdict = verdict->string;
    return true;
}

static bool proof_record_word(struct judge_context *context, struct proof_state *state,
                              const struct proof_item *item)
{
    int rank = proof_word_rank(item->verdict);
    if (rank < 0) {
        emit_not_proved(context, state->file, "unknown-verdict", item->name);
        return false;
    }
    state->worst = rank > state->worst ? rank : state->worst;
    if (state->file->new_lists_ok && !text_set_has(&state->file->new_promises, item->name)) {
        emit_not_proved(context, state->file, "damaged-result", item->name);
        return false;
    }
    return true;
}

static void proof_judge_item(struct judge_context *context, struct proof_state *state, const struct json_value *item)
{
    struct proof_item read;
    if (!proof_read_item(context, state, item, &read)) {
        return;
    }
    state->seen[state->seen_count++] = read.name;
    if (!proof_record_word(context, state, &read)) {
        return;
    }
    proof_emit_item(context, state->file, &read);
}

static void proof_check_missing(struct judge_context *context, const struct proof_state *state)
{
    if (!state->file->new_lists_ok) {
        return;
    }
    struct text_set seen;
    text_set_build(context->arena, state->seen, state->seen_count, &seen);
    for (size_t i = 0; i < state->file->new_promises.count; i++) {
        if (!text_set_has(&seen, state->file->new_promises.items[i])) {
            emit_not_proved(context, state->file, "missing-promise", state->file->new_promises.items[i]);
        }
    }
}

static bool refusal_whole(const struct json_value *refused)
{
    return refused != NULL && refused->kind == JSON_OBJECT &&
           promise_is_non_empty_string(json_get_literal(refused, "file")) &&
           promise_is_non_negative(json_get_literal(refused, "line")) &&
           promise_is_non_empty_string(json_get_literal(refused, "what")) &&
           promise_is_non_empty_string(json_get_literal(refused, "instead"));
}

static void judge_refused(struct judge_context *context, const struct promise_file *file,
                          const struct json_value *document)
{
    const struct json_value *refused = json_get_literal(document, "refused");
    if (!refusal_whole(refused) || json_get_literal(document, "promises")->count > 0) {
        emit_not_proved(context, file, "damaged-result", text_of(""));
        return;
    }
    struct json_value *finding = promise_base_finding(context, "promise-refused", SEVERITY_ERROR, file);
    json_put_literal(context->arena, finding, "source", json_get_literal(refused, "file"));
    json_put_literal(context->arena, finding, "line", json_get_literal(refused, "line"));
    json_put_literal(context->arena, finding, "reason", json_get_literal(refused, "what"));
    json_put_literal(context->arena, finding, "instead", json_get_literal(refused, "instead"));
}

static void judge_proof_document(struct judge_context *context, const struct promise_file *file,
                                 const struct json_value *document)
{
    if (json_is_string(json_get_literal(document, "verdict"), "refused")) {
        judge_refused(context, file, document);
        return;
    }
    const struct json_value *promises = json_get_literal(document, "promises");
    struct proof_state state = {file, arena_allocate(context->arena, (promises->count + 1) * sizeof *state.seen), 0, 0};
    for (size_t i = 0; i < promises->count; i++) {
        proof_judge_item(context, &state, promises->items[i]);
    }
    const struct json_value *overall = json_get_literal(document, "verdict");
    if (proof_word_rank(overall->string) != state.worst) {
        emit_not_proved(context, file, "verdict-mismatch", text_of(""));
    }
    proof_check_missing(context, &state);
}

static void judge_tested(struct judge_context *context, struct promise_file *file)
{
    for (size_t i = 0; i < file->new_promises.count; i++) {
        struct text name = file->new_promises.items[i];
        promise_emit_word_info(context, file, "tested", name);
        if (file->has_old_side && file->old_lists_ok && file->old_proved && text_set_has(&file->old_promises, name)) {
            emit_prove_weakened(context, file, name);
        }
    }
}

void promise_judge_proof(struct judge_context *context, struct promise_file *file, const struct json_value *entry)
{
    if (!file->new_sha_ok || !file->new_test_sha_ok) {
        emit_not_proved(context, file, "sha256-mismatch", text_of(""));
        return;
    }
    if (!file->new_lists_ok) {
        return;
    }
    if (!file->new_proved) {
        judge_tested(context, file);
        return;
    }
    if (!check_proof_binding(context, file, entry)) {
        return;
    }
    const struct json_value *proof = json_get_literal(entry, "proof");
    struct json_value *document = NULL;
    if (!parse_proof_bytes(context, file, proof, &document) || !check_proof_document(context, file, entry, document)) {
        return;
    }
    judge_proof_document(context, file, document);
}

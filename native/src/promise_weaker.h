#ifndef RIGOR_PROMISE_WEAKER_H
#define RIGOR_PROMISE_WEAKER_H

#include "approvals.h"
#include "judge.h"
#include "text_set.h"

enum { SHA256_HEX_LENGTH = 64 };
enum { PROMISE_COMPARE_UNWIND = 16 };

enum promise_status {
    PROMISE_CHANGED,
    PROMISE_UNCHANGED,
    PROMISE_ADDED,
    PROMISE_REMOVED
};

struct promise_approval_state {
    const struct approval_set *set;
    struct approval_stems used;
    size_t capacity;
};

struct promise_file {
    struct text path;
    struct text shown;
    struct text target;
    enum promise_status status;
    bool old_proved;
    long long old_unwind;
    bool new_proved;
    long long new_unwind;
    struct text old_sha256;
    struct text new_sha256;
    struct text old_text_sha256;
    struct text new_text_sha256;
    struct text new_test_sha256;
    struct text_set old_promises;
    struct text_set new_promises;
    bool old_lists_ok;
    bool new_lists_ok;
    bool hashes_ok;
    bool old_sha_ok;
    bool new_sha_ok;
    bool new_test_sha_ok;
    bool has_old_path;
    bool old_path_matched;
    struct text old_path;
    bool has_old_side;
    struct promise_approval_state *approvals;
};

bool promise_is_sha256(const struct json_value *value);
bool promise_is_non_negative(const struct json_value *value);
bool promise_is_non_empty_string(const struct json_value *value);
struct text promise_approval_scope(struct arena *arena, const struct promise_file *file, struct text name);
void promise_put_scope(struct judge_context *context, struct json_value *finding, const struct promise_file *file,
                       struct text name);
struct json_value *promise_base_finding(struct judge_context *context, const char *rule, enum severity severity,
                                        const struct promise_file *file);
enum severity promise_severity_for(struct judge_context *context, const struct promise_file *file, struct text name);
enum severity promise_severity_scope(struct judge_context *context, const struct promise_file *file, struct text scope);
void promise_not_compared(struct judge_context *context, const struct promise_file *file, const char *reason,
                          struct text function);
void promise_emit_weakened(struct judge_context *context, const struct promise_file *file, struct text name,
                           const struct json_value *entry);
void promise_emit_undecided(struct judge_context *context, const struct promise_file *file, struct text name,
                            const struct json_value *entry);
void promise_emit_function_info(struct judge_context *context, const struct promise_file *file, const char *rule,
                                struct text name);
void promise_emit_word_info(struct judge_context *context, const struct promise_file *file, const char *word,
                            struct text name);
long long promise_effective_unwind(bool proved, long long unwind);
bool promise_bound_smaller(const struct promise_file *file);
bool promise_needs_compare(const struct promise_file *file);
void promise_judge_proof(struct judge_context *context, struct promise_file *file, const struct json_value *entry);
void promise_judge_changed_result(struct judge_context *context, const struct promise_file *file,
                                  const struct json_value *result);
void promise_judge_same_text_result(struct judge_context *context, const struct promise_file *file,
                                    const struct json_value *result);
bool promise_judge_global(struct judge_context *context, struct promise_file *files, size_t count);

#endif

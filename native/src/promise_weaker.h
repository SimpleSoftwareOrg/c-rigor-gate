#ifndef RIGOR_PROMISE_WEAKER_H
#define RIGOR_PROMISE_WEAKER_H

#include "approvals.h"
#include "judge.h"
#include "text_set.h"

enum { SHA256_HEX_LENGTH = 64 };

struct promise_approval_state {
    const struct approval_set *set;
    struct approval_stems used;
    size_t capacity;
};

struct promise_file {
    struct text path;
    struct text shown;
    struct text target;
    long long old_unwind;
    long long new_unwind;
    struct text old_sha256;
    struct text new_sha256;
    struct text old_text_sha256;
    struct text new_text_sha256;
    struct text_set old_promises;
    struct text_set new_promises;
    bool has_lists;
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
void promise_not_compared(struct judge_context *context, const struct promise_file *file, const char *reason,
                          struct text function);
void promise_emit_weakened(struct judge_context *context, const struct promise_file *file, struct text name,
                           const struct json_value *entry);
void promise_emit_undecided(struct judge_context *context, const struct promise_file *file, struct text name,
                            const struct json_value *entry);
void promise_emit_function_info(struct judge_context *context, const struct promise_file *file, const char *rule,
                                struct text name);
void promise_judge_changed_result(struct judge_context *context, const struct promise_file *file,
                                  const struct json_value *result);
void promise_judge_same_text_result(struct judge_context *context, const struct promise_file *file,
                                    const struct json_value *result);

#endif

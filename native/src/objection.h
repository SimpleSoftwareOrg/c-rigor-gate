#ifndef RIGOR_OBJECTION_H
#define RIGOR_OBJECTION_H

#include "arena.h"
#include "failure.h"
#include "json.h"
#include "text.h"

enum objection_limit {
    OBJECTION_FILE_MAX = 16384,
    OBJECTION_PATH_MAX = 1024,
    OBJECTION_FUNCTION_MAX = 128,
    OBJECTION_GIVEN_MEMBERS_MAX = 64,
    OBJECTION_GIVEN_DEPTH_MAX = 8,
    OBJECTION_NONCE_MAX = 64
};

enum objection_outcome {
    OBJECTION_OUTSIDE,
    OBJECTION_CONFIRMED,
    OBJECTION_NOT_CONFIRMED,
    OBJECTION_BAD,
    OBJECTION_ERROR
};

struct objection {
    struct text path;
    struct text function;
    const struct json_value *given;
};

struct objection_harness {
    const struct objection *objection;
    struct text promise_include;
    struct text promise_source;
};

struct objection_problem {
    struct text key;
    struct text message;
    bool named;
};

bool objection_read_file(struct arena *arena, const char *file, struct objection *objection, struct objection_problem *problem);
bool objection_parse(struct arena *arena, struct text bytes, struct objection *objection, struct objection_problem *problem);
bool objection_initializer(struct arena *arena, const struct json_value *given, struct text *initializer,
                           struct objection_problem *problem);
bool objection_harness_source(struct arena *arena, const struct objection_harness *harness, struct text *source,
                              struct objection_problem *problem);
bool objection_answer_write(struct arena *arena, const char *path, const char *word, struct failure *failure);
const char *objection_outcome_word(enum objection_outcome outcome);
bool objection_result_read(struct text bytes, struct text nonce, enum objection_outcome *outcome,
                           struct objection_problem *problem);
bool objection_identifier(struct text name);

#endif

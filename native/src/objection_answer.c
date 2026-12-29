#include "objection_internal.h"

#include "buffer.h"
#include "file_io.h"

#include <string.h>

static const char *const answer_words[] = {"confirmed", "not-confirmed", "outside", "bad-objection", "error"};

const char *objection_outcome_word(enum objection_outcome outcome)
{
    switch (outcome) {
        case OBJECTION_OUTSIDE:
            return "outside";
        case OBJECTION_CONFIRMED:
            return "confirmed";
        case OBJECTION_NOT_CONFIRMED:
            return "not-confirmed";
        case OBJECTION_BAD:
            return "bad-objection";
        default:
            return "error";
    }
}

static bool answer_word_known(const char *word)
{
    for (size_t i = 0; i < sizeof answer_words / sizeof answer_words[0]; i++) {
        if (strcmp(word, answer_words[i]) == 0) {
            return true;
        }
    }
    return false;
}

bool objection_answer_write(struct arena *arena, const char *path, const char *word, struct failure *failure)
{
    if (!answer_word_known(word)) {
        return failure_raise(failure, "ValueError", text_of("unknown objection answer"));
    }
    struct buffer contents;
    buffer_start(&contents, arena);
    buffer_add_string(&contents, word);
    buffer_add_byte(&contents, '\n');
    return file_write_atomic(arena, path, buffer_text(&contents), failure);
}

static bool result_tail(struct text bytes, size_t offset, enum objection_outcome *outcome)
{
    struct text tail = {bytes.bytes + offset, bytes.length - offset};
    if (text_equal(tail, text_of("outside\n"))) {
        *outcome = OBJECTION_OUTSIDE;
        return true;
    }
    if (text_equal(tail, text_of("confirmed\n"))) {
        *outcome = OBJECTION_CONFIRMED;
        return true;
    }
    if (text_equal(tail, text_of("not-confirmed\n"))) {
        *outcome = OBJECTION_NOT_CONFIRMED;
        return true;
    }
    return false;
}

bool objection_result_read(struct text bytes, struct text nonce, enum objection_outcome *outcome,
                           struct objection_problem *problem)
{
    static const char prefix[] = "rigor-objection/1 ";
    size_t prefix_length = sizeof prefix - 1;
    if (nonce.length == 0 || nonce.length > OBJECTION_NONCE_MAX || bytes.length <= prefix_length + nonce.length + 1) {
        objection_refuse(problem, text_of(""), text_of("malformed harness result"));
        return false;
    }
    bool head_ok = memcmp(bytes.bytes, prefix, prefix_length) == 0 &&
                   memcmp(bytes.bytes + prefix_length, nonce.bytes, nonce.length) == 0 &&
                   bytes.bytes[prefix_length + nonce.length] == ' ';
    if (!head_ok || !result_tail(bytes, prefix_length + nonce.length + 1, outcome)) {
        objection_refuse(problem, text_of(""), text_of("malformed harness result"));
        return false;
    }
    return true;
}

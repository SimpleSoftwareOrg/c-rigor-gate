/* Words that only name a member of a struct or a union. There `alias` is a name like any other and binds no symbol. */
#ifndef PROMISE_SOURCE_MEMBERS_H
#define PROMISE_SOURCE_MEMBERS_H

#include "source_lex.h"

#include <stdbool.h>
#include <stdint.h>

/* One bit for each level of braces: the level holds the members of a struct or a union. */
typedef struct {
    src_tok_t before;
    src_tok_t earlier;
    uint64_t records;
    uint32_t braces;
    uint32_t round;
    uint32_t tag;
} source_members_t;

/* After every token of the text. */
void source_members_follow(source_members_t *members, const src_lex_t *lex, const src_tok_t *token);

/* The word is used as a member, `.alias` or `->alias`, or declares one: `const char *alias;`. `lex` stands behind it. */
bool source_members_name(const source_members_t *members, const src_lex_t *lex);

#endif

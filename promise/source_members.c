#include "source_members.h"

enum { NO_TAG = 0, TAG_BEGINS, TAG_NAMED, LEVELS_MAX = 64 };

static uint32_t next_tag(uint32_t tag, const src_lex_t *lex, const src_tok_t *token)
{
    if (src_lex_tok_equals(lex, token, "struct") || src_lex_tok_equals(lex, token, "union")) {
        return TAG_BEGINS;
    }
    return token->kind == SRC_TOK_IDENT && tag == TAG_BEGINS ? TAG_NAMED : NO_TAG;
}

static void open_level(source_members_t *members)
{
    members->braces++;
    members->round = 0U;
    if (members->braces < LEVELS_MAX) {
        uint64_t level = (uint64_t)1U << members->braces;
        members->records = members->tag != NO_TAG ? members->records | level : members->records & ~level;
    }
}

void source_members_follow(source_members_t *members, const src_lex_t *lex, const src_tok_t *token)
{
    if (src_lex_tok_equals(lex, token, "{")) {
        open_level(members);
    } else if (src_lex_tok_equals(lex, token, "}") && members->braces > 0U) {
        members->braces--;
        members->round = 0U;
    } else if (src_lex_tok_equals(lex, token, "(")) {
        members->round++;
    } else if (src_lex_tok_equals(lex, token, ")") && members->round > 0U) {
        members->round--;
    }
    members->tag = next_tag(members->tag, lex, token);
    members->earlier = members->before;
    members->before = *token;
}

static bool ends_declarator(src_lex_t lex)
{
    static const char *const ends[] = {";", ",", "[", ":"};
    src_tok_t next;
    if (!src_lex_next(&lex, &next)) {
        return false;
    }
    for (size_t idx = 0U; idx < sizeof ends / sizeof ends[0]; idx++) {
        if (src_lex_tok_equals(&lex, &next, ends[idx])) {
            return true;
        }
    }
    return false;
}

bool source_members_name(const source_members_t *members, const src_lex_t *lex)
{
    bool arrow = src_lex_tok_equals(lex, &members->before, ">") && src_lex_tok_equals(lex, &members->earlier, "-");
    if (arrow || src_lex_tok_equals(lex, &members->before, ".")) {
        return true;
    }
    bool record = members->braces < LEVELS_MAX && (members->records >> members->braces & 1U) != 0U;
    return record && members->round == 0U && ends_declarator(*lex);
}

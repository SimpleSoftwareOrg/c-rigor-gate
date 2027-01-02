#ifndef PROMISE_SOURCE_LEX_H
#define PROMISE_SOURCE_LEX_H

#include "limits.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    SRC_TOK_IDENT = 0,
    SRC_TOK_NUMBER,
    SRC_TOK_STRING,
    SRC_TOK_CHAR,
    SRC_TOK_PUNCT,
    SRC_TOK_DIRECTIVE,
    SRC_TOK_EOF
} src_tok_kind_t;

typedef struct {
    src_tok_kind_t kind;
    size_t off;
    size_t len;
    uint32_t line;
    uint32_t file_id;
} src_tok_t;

typedef struct {
    const char *text;
    size_t length;
    size_t pos;
    uint32_t file_id;
    uint32_t line;
    bool at_line_start;
    uint32_t depth;
    uint64_t levels;
    bool in_sys;
    bool headers;
    const char *error;
} src_lex_t;

void src_lex_init(src_lex_t *lex, const char *text, size_t length, const char *shown_path);

/* The words of headers are left out, unless the caller sets `headers` after src_lex_init. */
bool src_lex_next(src_lex_t *lex, src_tok_t *tok);

const char *src_lex_file(uint32_t file_id);

bool src_lex_tok_equals(const src_lex_t *lex, const src_tok_t *tok, const char *word);

#endif

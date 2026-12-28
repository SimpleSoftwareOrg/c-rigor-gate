#ifndef RIGOR_PROMISES_EXTRACT_H
#define RIGOR_PROMISES_EXTRACT_H

#include "clex.h"
#include "text_list.h"
#include "text_set.h"

struct promise_decl {
    struct text text;
    struct text display;
    struct text def_name;
    bool is_marker;
};

struct promise_lines {
    struct text_list tokens;
    struct text_list shown;
};

struct promise_file_data {
    struct text path;
    struct text dir;
    struct text blob;
    bool is_source;
    bool is_code;
    struct promise_decl *decls;
    size_t decl_count;
    struct text_set names;
};

bool promises_dir_of(struct text path, struct text *dir);
bool promises_is_c_file(struct text path);
bool promises_is_code_file(struct text path);
void promises_extract_file(struct arena *arena, const struct clex_nfa *lexer, struct text source, struct promise_file_data *data);
struct promise_lines promises_text_of(struct arena *arena, const struct promise_file_data *data, struct text name);
bool promises_lists_equal(struct text_list left, struct text_list right);
bool promises_others_equal(const struct promise_file_data *left, const struct promise_file_data *right, struct text name);
bool promises_file_equal(const struct promise_file_data *left, const struct promise_file_data *right);

#endif

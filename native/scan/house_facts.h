#ifndef RIGOR_SCAN_HOUSE_FACTS_H
#define RIGOR_SCAN_HOUSE_FACTS_H

#include "lexer.h"
#include "text_set.h"
#include "unit_structure.h"

struct house_state;

struct house_params {
    struct list headers;
    struct text package;
};

struct house_state *house_open(struct arena *arena);
bool house_wants_file(const struct unit_file *file);
void house_begin_file(struct house_state *house, struct text shown);
void house_take_piece(void *state, const struct piece *piece);
void house_end_file(struct house_state *house);
struct house_params house_header_params(struct unit_scan *scan);
bool house_param_fixed(struct unit_files *files, const struct house_params *params, const struct node *func, size_t place);
struct json_value *house_facts(struct unit_scan *scan, struct house_state *house);

#endif

#ifndef RIGOR_SCAN_NAMED_NUMBERS_H
#define RIGOR_SCAN_NAMED_NUMBERS_H

#include "expressions.h"

struct named_numbers {
    struct unit_files *files;
    struct id_map index;
    struct list values;
    struct id_map enums;
    struct list most;
};

void named_numbers_open(struct named_numbers *numbers, struct unit_files *files, const struct node *root);
void named_numbers_note(struct named_numbers *numbers, const struct node *node);
bool number_of(const struct named_numbers *numbers, const struct node *node, unsigned long long *number);
bool enum_most(const struct named_numbers *numbers, struct text type, unsigned long long *most);

#endif

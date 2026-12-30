#ifndef RIGOR_SCAN_INDENT_H
#define RIGOR_SCAN_INDENT_H

#include <stdbool.h>
#include <stddef.h>

struct indent {
    bool is_open;
};

size_t indent_drop(struct indent *indent, char *bytes, size_t length);

#endif

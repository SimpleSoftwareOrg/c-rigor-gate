#ifndef RIGOR_SCAN_TOOL_TABLE_H
#define RIGOR_SCAN_TOOL_TABLE_H

#include "tool.h"

struct tool {
    const char *name;
    enum tool_exit (*run)(struct work work, int argument_count, char **arguments);
};

struct tool_table {
    const struct tool *items;
    size_t count;
};

struct tool_table tool_table_scan(void);
const struct tool *tool_table_find(struct tool_table table, const char *name);
struct text tool_table_usage(struct arena *arena, struct tool_table table);
bool tool_table_is_sorted(struct tool_table table);

#endif

#include "tool_table.h"

#include "buffer.h"

#include <string.h>

enum { USAGE_WIDTH = 120 };

static const char usage_head[] = "usage: rigor-scan (";
static const char usage_continued[] = "\n                  |";
static const char usage_tail[] = ") ARGUMENT...\n";

static const struct tool scan_tools[] = {
    {"catalog_lock", catalog_lock_main},
    {"catalog_scan", catalog_scan_main},
    {"cscan", cscan_main},
    {"facts_batch", facts_batch_main},
    {"facts_inert", facts_inert_main},
    {"facts_modes", facts_modes_main},
    {"promise_scan", promise_scan_main},
    {"structure_scan", structure_scan_main},
    {"tp_facts", tp_facts_main},
    {"wiring_scan", wiring_scan_main},
};

struct tool_table tool_table_scan(void)
{
    struct tool_table table = {scan_tools, sizeof scan_tools / sizeof scan_tools[0]};
    return table;
}

const struct tool *tool_table_find(struct tool_table table, const char *name)
{
    for (size_t i = 0; i < table.count; i++) {
        if (strcmp(table.items[i].name, name) == 0) {
            return &table.items[i];
        }
    }
    return NULL;
}

static size_t add_name(struct buffer *usage, size_t line_start, const char *name)
{
    size_t length = strlen(name);
    if (usage->length - line_start + 3 + length > USAGE_WIDTH) {
        buffer_add_string(usage, usage_continued);
        line_start = usage->length - strlen(usage_continued) + 1;
    } else {
        buffer_add_string(usage, " |");
    }
    buffer_add_byte(usage, ' ');
    buffer_add(usage, name, length);
    return line_start;
}

struct text tool_table_usage(struct arena *arena, struct tool_table table)
{
    struct buffer usage;
    buffer_start(&usage, arena);
    buffer_add_string(&usage, usage_head);
    size_t line_start = 0;
    for (size_t i = 0; i < table.count; i++) {
        if (i == 0) {
            buffer_add_string(&usage, table.items[i].name);
        } else {
            line_start = add_name(&usage, line_start, table.items[i].name);
        }
    }
    buffer_add_string(&usage, usage_tail);
    return buffer_text(&usage);
}

bool tool_table_is_sorted(struct tool_table table)
{
    for (size_t i = 1; i < table.count; i++) {
        if (strcmp(table.items[i - 1].name, table.items[i].name) >= 0) {
            return false;
        }
    }
    return true;
}

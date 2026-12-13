#include "tool_table.h"

#include "utf8.h"

#include <stdio.h>

static bool are_readable(struct work work, int argument_count, char **arguments)
{
    for (int i = 0; i < argument_count; i++) {
        struct utf8_problem problem;
        if (utf8_find_problem(text_of(arguments[i]), &problem)) {
            return work_fail_literal(work, "UsageError", "rigor-scan: an argument is not UTF-8");
        }
    }
    return true;
}

static int run(const struct tool *tool, struct work work, int argument_count, char **arguments)
{
    bool readable = are_readable(work, argument_count, arguments);
    return (int)(readable ? tool->run(work, argument_count, arguments) : tool_report(work.failure));
}

static int misused(struct work work)
{
    struct text usage = tool_table_usage(work.arena, tool_table_scan());
    bool written = fwrite(usage.bytes, 1, usage.length, stderr) == usage.length;
    return written ? TOOL_MISUSED : TOOL_FAILED;
}

int main(int argument_count, char **arguments)
{
    const struct tool *tool = argument_count < 2 ? NULL : tool_table_find(tool_table_scan(), arguments[1]);
    struct arena arena;
    struct failure failure;
    arena_open(&arena);
    failure_clear(&failure);
    struct work work = {&arena, &failure};
    int code = tool == NULL ? misused(work) : run(tool, work, argument_count - 2, arguments + 2);
    arena_close(&arena);
    return code;
}

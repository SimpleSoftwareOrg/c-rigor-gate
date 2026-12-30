#include "indent.h"
#include "process.h"

#include <stdio.h>
#include <string.h>

enum { WIDE_LINES = 4096, WIDE_INDENT = 16384, MOST_FENCED = 1 << 25, LARGEST_DUMP = 256 };

static const char dump[] = "{\n"
                           "  \"name\": \"two  spaces\",\n"
                           "  \"value\": \"\\\"  a\\n   b  \\\"\",\n"
                           "\n"
                           "          \"inner\": [\n"
                           "                                                                      {\"id\":   1}\n"
                           "  ]\n"
                           "}\n"
                           "   ";

static const char without_indent[] = "{\n"
                                     "\"name\": \"two  spaces\",\n"
                                     "\"value\": \"\\\"  a\\n   b  \\\"\",\n"
                                     "\n"
                                     "\"inner\": [\n"
                                     "{\"id\":   1}\n"
                                     "]\n"
                                     "}\n";

static int failed = 0;

static void check(const char *name, bool is_right)
{
    failed += !is_right;
    printf("%s - %s\n", is_right ? "ok" : "not ok", name);
}

static bool is_dropped(size_t piece)
{
    struct indent indent = {false};
    char kept[LARGEST_DUMP];
    size_t length = 0;
    for (size_t start = 0; start < sizeof dump - 1; start += piece) {
        size_t left = sizeof dump - 1 - start;
        size_t count = left < piece ? left : piece;
        memcpy(kept + length, dump + start, count);
        length += indent_drop(&indent, kept + length, count);
    }
    return length == sizeof without_indent - 1 && memcmp(kept, without_indent, length) == 0;
}

static bool is_dropped_in_pieces(void)
{
    bool is_right = true;
    for (size_t piece = 1; piece < sizeof dump; piece++) {
        is_right = is_right && is_dropped(piece);
    }
    return is_right;
}

static bool is_kept_before_a_line_break(void)
{
    struct indent indent = {false};
    char bytes[] = "   first";
    return indent_drop(&indent, bytes, sizeof bytes - 1) == sizeof bytes - 1 && strcmp(bytes, "   first") == 0;
}

static bool emit_dump(void)
{
    bool is_written = true;
    for (size_t i = 0; i < sizeof dump - 1; i++) {
        is_written = is_written && fputc(dump[i], stdout) != EOF && fflush(stdout) == 0;
    }
    return is_written && fputs(dump, stderr) >= 0;
}

static bool emit_wide(void)
{
    bool is_written = true;
    for (size_t i = 0; i < WIDE_LINES; i++) {
        is_written = is_written && printf("\n%*s", WIDE_INDENT, "x") > 0;
    }
    return is_written;
}

typedef bool runner(struct work work, const struct list *command, struct finished_process *finished);

static bool run_self(struct work work, runner *run, const char *mode, struct finished_process *finished)
{
    struct list command = {NULL, 0, 0};
    list_add_text(work.arena, &command, text_of("/proc/self/exe"));
    list_add_text(work.arena, &command, text_of(mode));
    return run(work, &command, finished) && finished->return_code == 0;
}

static bool is_read(runner *run, const char *wanted)
{
    struct arena arena;
    struct failure failure;
    struct finished_process finished;
    arena_open(&arena);
    failure_clear(&failure);
    bool is_right = run_self((struct work){&arena, &failure}, run, "emit-dump", &finished) &&
                    text_equal(finished.output, text_of(wanted)) && text_equal(finished.errors, text_of(dump));
    arena_close(&arena);
    return is_right;
}

static bool is_small_with_wide_lines(void)
{
    struct arena arena;
    struct failure failure;
    struct finished_process finished;
    arena_open_fenced(&arena);
    failure_clear(&failure);
    bool is_right = run_self((struct work){&arena, &failure}, process_run_unindented, "emit-wide", &finished) &&
                    finished.output.length == (size_t)WIDE_LINES * 2 && arena_fenced_bytes() < MOST_FENCED;
    arena_close(&arena);
    return is_right;
}

int main(int argument_count, char **arguments)
{
    if (argument_count == 2 && strcmp(arguments[1], "emit-dump") == 0) {
        return emit_dump() ? 0 : 1;
    }
    if (argument_count == 2 && strcmp(arguments[1], "emit-wide") == 0) {
        return emit_wide() ? 0 : 1;
    }
    puts("1..5");
    check("the spaces after a line break go, those in a string and between words stay, wherever a read ends", is_dropped_in_pieces());
    check("spaces that no line break precedes stay", is_kept_before_a_line_break());
    check("an unindented run drops them from the output and leaves the errors as they are", is_read(process_run_unindented, without_indent));
    check("any other run leaves both as they are", is_read(process_run, dump));
    check("the memory of an unindented run does not grow with the indentation", is_small_with_wide_lines());
    return failed == 0 ? 0 : 1;
}

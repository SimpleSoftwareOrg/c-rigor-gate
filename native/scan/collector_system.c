#include "collector_system.h"

static void note_declared(struct collector *collector, unsigned name, bool vendor)
{
    bool opens = name == NAME_OPEN_PARENTHESIS && collector->toolchain.depth == 0;
    if (!vendor && opens && names_is_declarable(collector->names, collector->previous_system)) {
        id_map_add(collector->work.arena, &collector->declared, collector->previous_system, 0);
    }
    collector->previous_system = name;
}

void collector_scan_system_line(struct collector *collector, struct text line, struct scanned_file *file)
{
    struct token_reader reader;
    struct token token;
    tokens_open(&reader, collector->names, line);
    while (tokens_next(&reader, &token)) {
        toolchain_code_feed(&collector->toolchain, token, collector->place);
        file_scope_names_feed(&collector->file_scope, token);
        note_declared(collector, token.name, file->vendor);
        if (token.kind == TOKEN_IDENTIFIER) {
            id_map_add(collector->work.arena, &file->spelled, token.name, 0);
        }
    }
}

#include "product_functions.h"

#include "macro_numbers.h"
#include "pytext.h"

bool is_written_by_gate(const struct node *node)
{
    const struct unit_file *begin = node->begin.spelling.file;
    const struct unit_file *end = node->end.spelling.file;
    return begin != NULL && begin->gate && end != NULL && end->gate;
}

bool is_written_by_product(struct unit_files *files, const struct text_set *glue, const struct node *function)
{
    const struct point *place = &function->location.expansion;
    bool placed = function->location.present && point_in_product(place) && !node_is(function, NODE_IMPLICIT);
    return placed && !text_set_has(glue, unit_files_show(files, place->file));
}

bool function_result(struct text function, struct text *result)
{
    size_t opening = text_find(function, text_of("("), 0);
    struct text after = pytext_strip(text_from(function, opening < function.length ? opening + 1 : opening));
    *result = pytext_strip(text_slice(function, 0, opening));
    return after.length == 0 || after.bytes[0] != '*';
}

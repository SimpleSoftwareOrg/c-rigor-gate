#include "open_values.h"

#include "flow.h"
#include "guard.h"
#include "library_rules.h"
#include "objects.h"
#include "open_places.h"
#include "sources.h"
#include "text_marks.h"
#include "tree.h"
#include "tree_json.h"
#include "type_facts.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { LITERALS_MAX = 1U << 12 };

static const char g_names[] =
    "int __gate_sign(int); int __gate_same(const void *, const void *); double __gate_nan(double); float __gate_nanf(float); "
    "unsigned long __gate_whole(unsigned long, unsigned long); unsigned long __gate_inside(unsigned long, unsigned long); "
    "void __gate_known(int); long __gate_distance(const void *, const void *, unsigned long); "
    "const void *__gate_apart(const void *, const void *, unsigned long); "
    "const void *__gate_held(const void *, unsigned long); long __gate_element(long, unsigned long, unsigned long); "
    "long __gate_behind(long, unsigned long, unsigned long); void __gate_no_end(void);\n";

static const char g_bodies[] =
    "# 1 \"" PROMISE_HARNESS_FILE "\"\n"
    "int __gate_sign(int value) {\n"
    "    unsigned int any;\n"
    "    int size = (int)(any & 0x7fffffffU);\n"
    "    return value < 0 ? -1 - size : value == 0 ? 0 : size == 0 ? 1 : size;\n"
    "}\n"
    "#pragma CPROVER check push\n"
    "#pragma CPROVER check disable \"pointer-primitive\"\n"
    "static _Bool __gate_near(const char *left, const char *right, unsigned long place) {\n"
    "    return !__CPROVER_r_ok(left, place + 1) || !__CPROVER_r_ok(right, place + 1) || left[place] == right[place];\n"
    "}\n"
    "int __gate_same(const void *left, const void *right) {\n"
    "    int any;\n"
    "    if (__CPROVER_same_object(left, right)) { return left == right; }\n"
    "    if (left == 0 || right == 0) { return 0; }\n"
    "    if (!__CPROVER_r_ok(left, 1) || !__CPROVER_r_ok(right, 1)) { return any != 0; }\n"
    "    if (!__gate_shared) { return 0; }\n"
    "    return __gate_near(left, right, 0) && __gate_near(left, right, 1) && __gate_near(left, right, 2) &&\n"
    "        __gate_near(left, right, 3) && __gate_near(left, right, 4) && __gate_near(left, right, 5) &&\n"
    "        __gate_near(left, right, 6) && __gate_near(left, right, 7) && any != 0;\n"
    "}\n"
    "#pragma CPROVER check pop\n"
    "double __gate_nan(double value) {\n"
    "    unsigned long bits;\n"
    "    union { double number; unsigned long bits; } any;\n"
    "    any.bits = bits | 0x7ff0000000000000UL | (unsigned long)((bits & 0xfffffffffffffUL) == 0);\n"
    "    return value == value ? value : any.number;\n"
    "}\n"
    "float __gate_nanf(float value) {\n"
    "    unsigned int bits;\n"
    "    union { float number; unsigned int bits; } any;\n"
    "    any.bits = bits | 0x7f800000U | (unsigned int)((bits & 0x7fffffU) == 0);\n"
    "    return value == value ? value : any.number;\n"
    "}\n"
    "unsigned long __gate_whole(unsigned long size, unsigned long part) {\n"
    "    __CPROVER_assert(size % part == 0, \"a copy or a fill takes whole objects\");\n"
    "    return size;\n"
    "}\n"
    "unsigned long __gate_inside(unsigned long size, unsigned long room) {\n"
    "    __CPROVER_assert(size <= room, \"a copy or a fill stays inside the member\");\n"
    "    return size;\n"
    "}\n"
    "void __gate_known(int known) {\n"
    "    __CPROVER_assert(known, \"a call through a pointer finds a function\");\n"
    "}\n"
    "void __gate_no_end(void) {\n"
    "    __CPROVER_assert(0, \"a function with a value does not end without a return\");\n"
    "}\n"
    "long __gate_distance(const void *left, const void *right, unsigned long size) {\n"
    "    long begin = (long)__CPROVER_POINTER_OFFSET(left);\n"
    "    long end = (long)__CPROVER_POINTER_OFFSET(right);\n"
    "    _Bool found = left != 0 && right != 0 && __CPROVER_same_object(left, right);\n"
    "    __CPROVER_assert(found, \"two pointers with a distance lead into one object\");\n"
    "    __CPROVER_assert(!found || (begin >= 0 && end >= 0 && (begin > end ? begin : end) <= (long)__CPROVER_OBJECT_SIZE(left)),\n"
    "        \"two pointers with a distance stay inside the object\");\n"
    "    __CPROVER_assert((begin - end) % (long)size == 0, \"the distance of two pointers is a number of whole elements\");\n"
    "    return (begin - end) / (long)size;\n"
    "}\n"
    "const void *__gate_apart(const void *to, const void *from, unsigned long size) {\n"
    "    unsigned long target = __CPROVER_POINTER_OFFSET(to);\n"
    "    unsigned long source = __CPROVER_POINTER_OFFSET(from);\n"
    "    __CPROVER_assert(!__CPROVER_same_object(to, from) || target == source || (target < source ? source - target : target - source) >= size,\n"
    "        \"a struct is not copied onto a part of itself\");\n"
    "    return from;\n"
    "}\n"
    "#pragma CPROVER check push\n"
    "#pragma CPROVER check disable \"pointer-primitive\"\n"
    "const void *__gate_held(const void *place, unsigned long size) {\n"
    "    __CPROVER_assert(place != 0 && __CPROVER_r_ok(place, size), \"an address inside an object needs the whole object\");\n"
    "    return place;\n"
    "}\n"
    "#pragma CPROVER check pop\n"
    "long __gate_element(long index, unsigned long room, unsigned long size) {\n"
    "    __CPROVER_assert(index >= 0 && (unsigned long)index < room / size, \"an index leads to an element of its array\");\n"
    "    return index;\n"
    "}\n"
    "long __gate_behind(long index, unsigned long room, unsigned long size) {\n"
    "    __CPROVER_assert(index >= 0 && (unsigned long)index <= room / size, \"an index leads into its array or just behind it\");\n"
    "    return index;\n"
    "}\n";

static char g_text[sizeof g_bodies + 64U];
static char g_model_path[PROMISE_PATH_MAX];

static bool single(uint32_t node)
{
    return strcmp(tree_name(tree_node(node)->text), "float") == 0;
}

static bool mark_number(uint32_t node, const char **error)
{
    return single(node) ? text_marks_wrap(node, "__gate_nanf((float)(", "))", error) : text_marks_wrap(node, "__gate_nan((double)(", "))", error);
}

/* `sum += step`: the place is named once, the value goes through the function before it is stored. */
static bool mark_compound(uint32_t node, const char **error)
{
    uint32_t place = tree_part(node, 0U);
    bool is_float = single(place);
    text_change_t swap = text_marks_at(node, tree_node(place)->end, is_float ? "); *__gate_place = __gate_nanf((float)(*__gate_place "
                                                                         : "); *__gate_place = __gate_nan((double)(*__gate_place ");
    swap.after = " (";
    swap.takes = 2U;
    swap.keeps_sign = true;
    return text_marks_wrap(node, is_float ? "({ float *__gate_place = &(" : "({ double *__gate_place = &(", "))); *__gate_place; })", error) &&
           text_patch_close(&swap, error);
}

/* Two functions never share a place, and no byte of them can be read. */
static bool leads_to_function(uint32_t node)
{
    return type_facts_pointee(tree_unit_of(node), tree_node(node)->text).function;
}

static bool compares_places(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    uint32_t left = tree_part(node, 0U);
    uint32_t right = tree_part(node, 1U);
    return item->kind == TREE_BINARY && item->op == OP_EQUALITY && tree_node(left)->type == TYPE_POINTER &&
           !leads_to_function(left) && !tree_null_constant(left) && !tree_null_constant(right);
}

static bool mark_places(uint32_t node, const char **error)
{
    text_change_t swap = text_marks_at(node, tree_node(tree_part(node, 0U))->end, ", ");
    swap.takes = 2U;
    bool equal = (tree_node(node)->flags & TREE_UNEQUAL) == 0U;
    return text_marks_wrap(node, equal ? "__gate_same(" : "(!__gate_same(", equal ? ")" : "))", error) && text_patch_close(&swap, error);
}

static bool mark_call(uint32_t node, const char **error)
{
    uint32_t callee = flow_callee(node);
    library_kind_t kind = callee == TREE_NONE ? LIBRARY_UNKNOWN : library_kind(tree_name(tree_node(callee)->name));
    if (callee == TREE_NONE || flow_definition(callee) != TREE_NONE) {
        return true;
    }
    if (kind == LIBRARY_SIGN || kind == LIBRARY_BYTES) {
        return text_marks_wrap(node, "__gate_sign(", ")", error);
    }
    return true;
}

static bool mark_one(uint32_t node, const char **error)
{
    const tree_node_t *item = tree_node(node);
    if (item->kind == TREE_CALL) {
        return mark_call(node, error);
    }
    if (item->kind == TREE_COMPOUND_ASSIGN && tree_node(tree_part(node, 0U))->type == TYPE_FLOATING) {
        return mark_compound(node, error);
    }
    bool computed = item->kind == TREE_BINARY && item->op == OP_ARITHMETIC && item->type == TYPE_FLOATING;
    bool converted = item->kind == TREE_CAST && item->cast == CAST_FLOATING &&
                     tree_node(tree_skip_parens(tree_part(node, 0U)))->kind != TREE_LITERAL;
    if (computed || converted) {
        return mark_number(node, error);
    }
    return !compares_places(node) || mark_places(node, error);
}

/* The compiler needs the value of a static object or a label itself: no function may be called there. */
static bool holds_no_call(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    return item->kind == TREE_IGNORED || item->kind == TREE_LITERAL || item->kind == TREE_RECORD || item->kind == TREE_TYPE_NAME ||
           (item->flags & TREE_FIXED) != 0U || (item->kind == TREE_VARIABLE && (item->flags & TREE_STATIC) != 0U);
}

static bool gives_nothing(uint32_t function)
{
    const char *type = tree_name(tree_node(function)->text);
    const char *brackets = strstr(type, " (");
    if (brackets == NULL || brackets[2] == '*') {
        return false;
    }
    uint32_t result = tree_add_name(type, (size_t)(brackets - type));
    return result != TREE_NONE && type_facts_of(tree_unit_of(function), result).nothing;
}

static uint32_t last_part(uint32_t node)
{
    uint32_t last = TREE_NONE;
    for (uint32_t part = tree_node(node)->first; part != TREE_NONE; part = tree_node(part)->next) {
        last = tree_node(part)->kind == TREE_IGNORED ? last : part;
    }
    return last;
}

/* A caller that uses the value of a function that ended without one may see another value at each use, and the prover takes one. */
static bool mark_end(uint32_t function, const char **error)
{
    uint32_t body = last_part(function);
    uint32_t last = body == TREE_NONE ? TREE_NONE : last_part(body);
    if (body == TREE_NONE || tree_node(body)->kind != TREE_BLOCK || gives_nothing(function) ||
        (last != TREE_NONE && tree_node(last)->kind == TREE_RETURN)) {
        return true;
    }
    text_marks_use();
    text_change_t change = text_marks_at(body, tree_node(body)->end - 1U, " __gate_no_end(); ");
    return text_patch_open(&change, error);
}

bool open_values_mark(uint32_t function, const char **error)
{
    if (!mark_end(function, error)) {
        return false;
    }
    uint32_t end = tree_end(function);
    uint32_t node = function + 1U;
    while (node < end) {
        if (holds_no_call(node)) {
            node = tree_end(node);
        } else if (mark_one(node, error) && open_places_mark(node, error)) {
            node++;
        } else {
            return false;
        }
    }
    return true;
}

static bool wrap_size(uint32_t size_argument, text_change_t *close, const char *before, const char **error)
{
    text_change_t open = text_marks_at(size_argument, tree_node(size_argument)->offset, before);
    text_marks_use();
    return text_patch_open(&open, error) && text_patch_close(close, error);
}

bool open_values_whole(uint32_t size_argument, uint32_t from, uint32_t end, const char **error)
{
    text_change_t close = text_marks_at(size_argument, tree_node(size_argument)->end, end > from ? "), sizeof(*(" : "), 8UL)");
    close.after = end > from ? ")))" : "";
    close.copy_from = from;
    close.copy_end = end;
    return wrap_size(size_argument, &close, "__gate_whole((", error);
}

bool open_values_inside(uint32_t size_argument, uint32_t from, uint32_t end, const char **error)
{
    text_change_t close = text_marks_at(size_argument, tree_node(size_argument)->end, "), sizeof(");
    close.after = "))";
    close.copy_from = from;
    close.copy_end = end;
    return wrap_size(size_argument, &close, "__gate_inside((", error);
}

static bool lasting(const tree_node_t *item)
{
    return item->kind == TREE_VARIABLE && (item->flags & (TREE_FILE_SCOPE | TREE_STATIC | TREE_EXTERN)) != 0U;
}

/* The compiler may keep a text, or a compound literal, and any other object with the same bytes at one place. */
static bool share_with_objects(void)
{
    bool nameless = false;
    bool named = false;
    for (uint32_t node = 0U; node < tree_node_count() && !(nameless && named); node++) {
        const tree_node_t *item = tree_node(node);
        bool literal = item->kind == TREE_COMPOUND_LITERAL;
        bool local = item->kind == TREE_VARIABLE && (item->type == TYPE_ARRAY || item->type == TYPE_RECORD);
        nameless = nameless || (item->flags & TREE_STRING) != 0U || literal;
        named = named || ((lasting(item) || local) && tree_in_product(node)) || literal;
    }
    return nameless && named;
}

/* Two texts of the program may share their storage when one is the end of the other. */
static bool share_texts(void)
{
    static const char *texts[LITERALS_MAX];
    uint32_t count = 0U;
    for (uint32_t node = 0U; node < tree_node_count(); node++) {
        const tree_node_t *item = tree_node(node);
        if ((item->flags & TREE_STRING) == 0U || item->name == TREE_NONE) {
            continue;
        }
        const char *text = strchr(tree_name(item->name), '"') == NULL ? "" : strchr(tree_name(item->name), '"') + 1;
        for (uint32_t idx = 0U; idx < count; idx++) {
            size_t left = strlen(text);
            size_t right = strlen(texts[idx]);
            bool ends = left < right ? strcmp(texts[idx] + right - left, text) == 0 : strcmp(text + left - right, texts[idx]) == 0;
            if (ends) {
                return true;
            }
        }
        if (count >= (uint32_t)LITERALS_MAX) {
            return true;
        }
        texts[count++] = text;
    }
    return false;
}

bool open_values_declare(const char **error)
{
    for (uint32_t unit = 0U; text_marks_used() && unit < tree_unit_count(); unit++) {
        text_change_t change = {unit, 0U, g_names, "", 0U, 0U, 0U, false};
        if (text_patch_needed(unit) && !text_patch_close(&change, error)) {
            return false;
        }
    }
    return true;
}

bool open_values_shared(void)
{
    return share_texts() || share_with_objects();
}

const char *open_values_bodies(bool shared, size_t *length)
{
    int written = snprintf(g_text, sizeof g_text, "enum { __gate_shared = %d };\n%s", shared ? 1 : 0, g_bodies);
    *length = (size_t)written;
    return g_text;
}

bool open_values_write_model(const char **error)
{
    size_t length = 0U;
    if (!text_marks_used()) {
        return true;
    }
    const char *text = open_values_bodies(open_values_shared(), &length);
    if (!promise_write_temp_file(text, length, g_model_path, error)) {
        return false;
    }
    promise_model_set(g_model_path);
    return true;
}

void open_values_cleanup(void)
{
    if (g_model_path[0] != '\0') {
        (void)unlink(g_model_path);
    }
}

#include "type_facts.h"

#include "tree_types.h"

#include "limits.h"

#include <stdio.h>
#include <string.h>

enum { SLOTS = 1U << 18, DEPTH_MAX = 24, SPACE_TYPEDEF = 0, SPACE_RECORD = 1, SPACES = 2 };

typedef struct {
    uint32_t name;
    uint32_t place;
    uint32_t node;
    bool twice;
} slot_t;

typedef struct {
    char text[PROMISE_NAME_MAX * 2U];
    size_t length;
} type_text_t;

static slot_t g_slots[SLOTS];
static uint32_t g_slot_count;

static type_facts_t facts_of_text(uint32_t unit, const type_text_t *type, uint32_t depth);

static slot_t *find_slot(uint32_t name, uint32_t unit, uint32_t space)
{
    uint32_t place = unit * (uint32_t)SPACES + space;
    uint32_t slot = (name * 2654435761U ^ place * 40503U) & ((uint32_t)SLOTS - 1U);
    while (g_slots[slot].name != TREE_NONE && (g_slots[slot].name != name || g_slots[slot].place != place)) {
        slot = (slot + 1U) & ((uint32_t)SLOTS - 1U);
    }
    return &g_slots[slot];
}

static bool has_fields(uint32_t record)
{
    for (uint32_t child = tree_node(record)->first; child != TREE_NONE; child = tree_node(child)->next) {
        if (tree_node(child)->kind == TREE_FIELD || tree_node(child)->kind == TREE_RECORD) {
            return true;
        }
    }
    return false;
}

static bool remember(uint32_t node, uint32_t unit, uint32_t space, const char **error)
{
    const tree_node_t *item = tree_node(node);
    slot_t *slot = find_slot(item->name, unit, space);
    if (slot->name == TREE_NONE) {
        if (g_slot_count * 2U >= (uint32_t)SLOTS) {
            *error = "too many types for the checks of memory";
            return false;
        }
        g_slot_count++;
        slot_t fresh = {item->name, unit * (uint32_t)SPACES + space, node, false};
        *slot = fresh;
    } else if (space == (uint32_t)SPACE_TYPEDEF) {
        slot->twice = slot->twice || tree_node(slot->node)->text != item->text;
    } else {
        slot->twice = slot->twice || has_fields(slot->node);
        slot->node = node;
    }
    return true;
}

bool type_facts_collect(const char **error)
{
    memset(g_slots, 0xff, sizeof g_slots);
    g_slot_count = 0U;
    for (uint32_t unit = 0U; unit < tree_unit_count(); unit++) {
        uint32_t end = tree_unit_end(unit);
        for (uint32_t node = tree_unit(unit)->first; node < end; node++) {
            const tree_node_t *item = tree_node(node);
            bool alias = (item->flags & TREE_TYPEDEF) != 0U;
            bool record = item->kind == TREE_RECORD && has_fields(node);
            if ((!alias && !record) || item->name == TREE_NONE) {
                continue;
            }
            if (!remember(node, unit, alias ? SPACE_TYPEDEF : SPACE_RECORD, error)) {
                return false;
            }
        }
    }
    return true;
}

static uint64_t mix_text(uint64_t key, const char *text, size_t length)
{
    for (size_t pos = 0U; pos < length; pos++) {
        key = (key ^ (uint64_t)(unsigned char)text[pos]) * 1099511628211ULL;
    }
    return key;
}

static uint64_t mix_key(uint64_t key, uint64_t more)
{
    return (key ^ more) * 1099511628211ULL + 0x9e3779b97f4a7c15ULL;
}

static uint64_t key_of(const char *text, size_t length)
{
    return mix_text(1469598103934665603ULL, text, length);
}

static bool starts(const type_text_t *type, const char *word)
{
    return strncmp(type->text, word, strlen(word)) == 0;
}

static bool ends(const type_text_t *type, const char *word)
{
    size_t length = strlen(word);
    return type->length >= length && memcmp(type->text + type->length - length, word, length) == 0;
}

static void cut_front(type_text_t *type, size_t count)
{
    memmove(type->text, type->text + count, type->length - count + 1U);
    type->length -= count;
}

static void cut_end(type_text_t *type, size_t count)
{
    type->length -= count;
    type->text[type->length] = '\0';
}

static bool cut_one_qualifier(type_text_t *type, bool *constant)
{
    static const char *const words[] = {"const", "volatile", "restrict"};
    for (size_t idx = 0U; idx < sizeof words / sizeof words[0]; idx++) {
        size_t length = strlen(words[idx]);
        bool front = starts(type, words[idx]) && type->text[length] == ' ' && strchr(type->text, '*') == NULL;
        bool back = ends(type, words[idx]) && type->length > length &&
                    (type->text[type->length - length - 1U] == ' ' || type->text[type->length - length - 1U] == '*');
        if (!front && !back) {
            continue;
        }
        *constant = *constant || idx == 0U;
        if (front) {
            cut_front(type, length + 1U);
        } else {
            cut_end(type, length);
        }
        return true;
    }
    return false;
}

static void cut_qualifiers(type_text_t *type, bool *constant)
{
    do {
        while (ends(type, " ")) {
            cut_end(type, 1U);
        }
    } while (cut_one_qualifier(type, constant));
}

static bool read_type(uint32_t type_text, type_text_t *out)
{
    int written = snprintf(out->text, sizeof out->text, "%s", tree_name(type_text));
    out->length = written < 0 ? 0U : (size_t)written;
    if (out->length == 0U || out->length >= sizeof out->text) {
        out->text[0] = '\0';
        out->length = 0U;
        return false;
    }
    return true;
}

/* A name of another type, such as `typedef int *place_t`, leads to that type. A record without a name keeps the name of its typedef. */
static bool open_alias(uint32_t unit, type_text_t *type, bool *constant)
{
    uint32_t name = tree_name_find(type->text);
    const slot_t *slot = name == TREE_NONE ? NULL : find_slot(name, unit, SPACE_TYPEDEF);
    if (slot == NULL || slot->name == TREE_NONE || slot->twice) {
        return false;
    }
    const tree_node_t *alias = tree_node(slot->node);
    type_text_t inner;
    bool nameless_record = alias->ref != TREE_NONE && tree_node(alias->ref)->kind == TREE_RECORD && tree_node(alias->ref)->name == TREE_NONE;
    if (nameless_record || !read_type(alias->text, &inner) || strcmp(inner.text, type->text) == 0) {
        return false;
    }
    *type = inner;
    cut_qualifiers(type, constant);
    return true;
}

static type_facts_t unclear_facts(const type_text_t *type)
{
    type_facts_t facts = {0};
    facts.key = key_of(type->text, type->length);
    facts.unclear = true;
    return facts;
}

static char inner_sign(const type_text_t *type)
{
    tree_text_t text = {type->text, type->length};
    return tree_type_inner_sign(text);
}

/* `int (*)[3]` leads to `int[3]`, `void (*)(int)` to `void (int)`, `int *` to `int`. */
static bool cut_pointer(type_text_t *type)
{
    char sign = inner_sign(type);
    char *middle = strstr(type->text, "(*)");
    if (sign == ')' && middle != NULL) {
        size_t rest = strlen(middle + 3U);
        memmove(middle, middle + 3U, rest + 1U);
        type->length -= 3U;
        return true;
    }
    if (sign != '\0' || !ends(type, "*")) {
        return false;
    }
    cut_end(type, 1U);
    return true;
}

/* `int (*const)(void)` and `int (*const[2])[3]`: const stands after the last star before the name. */
static bool constant_inside(const type_text_t *type)
{
    const char *open = strstr(type->text, "(*");
    if (open == NULL) {
        return false;
    }
    bool constant = false;
    for (const char *place = open; *place != '\0' && *place != ')' && *place != '['; place++) {
        constant = *place != '*' && (constant || strncmp(place, "const", 5U) == 0);
    }
    return constant;
}

/* The key of a pointer holds the name of what it leads to, not its parts, so that a list may lead to itself. */
static type_facts_t pointer_facts(uint32_t unit, const type_text_t *type, uint32_t depth)
{
    type_facts_t facts = {0};
    facts.address = true;
    facts.constant = constant_inside(type);
    facts.size = 8U;
    facts.align = 8U;
    type_text_t target = *type;
    bool constant = false;
    if (!cut_pointer(&target)) {
        facts.key = mix_key(key_of(type->text, type->length), 1U);
        return facts;
    }
    cut_qualifiers(&target, &constant);
    for (uint32_t step = 0U; step < (uint32_t)DEPTH_MAX && open_alias(unit, &target, &constant); step++) {
    }
    bool record = starts(&target, "struct ") || starts(&target, "union ");
    type_facts_t inner = {0};
    if (record) {
        inner.key = key_of(target.text, target.length);
    } else {
        inner = facts_of_text(unit, &target, depth + 1U);
    }
    facts.key = mix_key(inner.key, constant || inner.constant ? 3U : 2U);
    return facts;
}

static bool nameless(const type_text_t *type)
{
    return strstr(type->text, "(unnamed") != NULL || strstr(type->text, "(anonymous") != NULL;
}

/* The number of elements in all the brackets at the end of an array type; `[]` is none. */
static uint64_t count_elements(const type_text_t *type)
{
    uint64_t count = 1U;
    for (const char *place = strchr(type->text, '['); place != NULL; place = strchr(place + 1, '[')) {
        uint64_t length = 0U;
        for (place++; *place >= '0' && *place <= '9'; place++) {
            length = length * 10U + (uint64_t)(*place - '0');
        }
        count *= length;
    }
    return count;
}

/* The next member of a struct comes at its own alignment; every member of a union comes at the begin. */
static void place_part(type_facts_t *facts, const type_facts_t *part, bool overlaps)
{
    uint64_t align = part->align == 0U ? 1U : part->align;
    uint64_t begin = overlaps ? 0U : (facts->size + align - 1U) / align * align;
    facts->gaps = facts->gaps || part->gaps || (!overlaps && begin != facts->size) ||
                  (overlaps && facts->size != 0U && facts->size != part->size);
    facts->size = begin + part->size > facts->size ? begin + part->size : facts->size;
    facts->align = (uint32_t)(align > facts->align ? align : facts->align);
}

static void join_facts(type_facts_t *facts, const type_facts_t *part, bool overlaps)
{
    facts->key = mix_key(mix_key(facts->key, part->key), part->constant ? 5U : 4U);
    facts->address = facts->address || part->address;
    facts->truth = facts->truth || part->truth;
    facts->strict = facts->strict || part->strict;
    facts->frozen = facts->frozen || part->frozen || part->constant;
    facts->unclear = facts->unclear || part->unclear || part->function || part->nothing;
    place_part(facts, part, overlaps);
}

static type_facts_t inner_record_facts(uint32_t unit, uint32_t record, uint32_t depth);

/* A member whose type has no name comes after that type. */
static type_facts_t field_facts(uint32_t unit, uint32_t field, uint32_t record, uint32_t depth)
{
    type_text_t type;
    if (!read_type(tree_node(field)->text, &type) || !nameless(&type) || strchr(type.text, '*') != NULL || record == TREE_NONE) {
        return facts_of_text(unit, &type, depth + 1U);
    }
    type_facts_t facts = inner_record_facts(unit, record, depth + 1U);
    facts.size *= count_elements(&type);
    return facts;
}

static void add_parts(uint32_t unit, uint32_t record, type_facts_t *facts, uint32_t depth)
{
    if (depth > (uint32_t)DEPTH_MAX) {
        facts->unclear = true;
        return;
    }
    uint32_t inner = TREE_NONE;
    bool overlaps = (tree_node(record)->flags & TREE_UNION) != 0U;
    facts->strict = facts->strict || (tree_node(record)->flags & TREE_ALIGNED) != 0U;
    for (uint32_t child = tree_node(record)->first; child != TREE_NONE; child = tree_node(child)->next) {
        const tree_node_t *item = tree_node(child);
        facts->strict = facts->strict || (item->flags & TREE_ALIGNED) != 0U;
        if (item->kind == TREE_RECORD) {
            inner = child;
        } else if (item->kind == TREE_FIELD) {
            type_facts_t part = field_facts(unit, child, inner, depth);
            part.unclear = part.unclear || (item->flags & TREE_BITS) != 0U;
            join_facts(facts, &part, overlaps);
        }
    }
    uint64_t align = facts->align == 0U ? 1U : facts->align;
    facts->gaps = facts->gaps || facts->size % align != 0U;
    facts->uneven = overlaps && (facts->size % align != 0U || facts->strict || facts->unclear);
    facts->size = (facts->size + align - 1U) / align * align;
}

static type_facts_t inner_record_facts(uint32_t unit, uint32_t record, uint32_t depth)
{
    type_facts_t facts = {0};
    add_parts(unit, record, &facts, depth);
    return facts;
}

static type_facts_t record_facts(uint32_t unit, const type_text_t *type, uint32_t record, uint32_t depth)
{
    type_facts_t facts = {0};
    facts.key = key_of(type->text, type->length);
    add_parts(unit, record, &facts, depth);
    return facts;
}

type_facts_t type_facts_record(uint32_t unit, uint32_t record)
{
    type_facts_t facts = {0};
    facts.key = key_of(tree_name(tree_node(record)->name), strlen(tree_name(tree_node(record)->name)));
    add_parts(unit, record, &facts, 0U);
    facts.key |= 1U;
    return facts;
}

static type_facts_t tagged_facts(uint32_t unit, const type_text_t *type, uint32_t depth)
{
    uint32_t name = tree_name_find(strchr(type->text, ' ') + 1);
    const slot_t *slot = name == TREE_NONE ? NULL : find_slot(name, unit, SPACE_RECORD);
    if (slot == NULL || slot->name == TREE_NONE || slot->twice) {
        return unclear_facts(type);
    }
    return record_facts(unit, type, slot->node, depth);
}

typedef struct {
    const char *word;
    uint32_t size;
} plain_type_t;

static const plain_type_t *plain_type(const type_text_t *type)
{
    static const plain_type_t words[] = {
        {"char", 1U}, {"signed char", 1U}, {"unsigned char", 1U}, {"short", 2U}, {"unsigned short", 2U}, {"int", 4U}, {"unsigned int", 4U},
        {"long", 8U}, {"unsigned long", 8U}, {"long long", 8U}, {"unsigned long long", 8U}, {"float", 4U}, {"double", 8U}, {"_Bool", 1U},
        {"void", 1U}
    };
    static const plain_type_t enumeration = {"enum", 4U};
    for (size_t idx = 0U; idx < sizeof words / sizeof words[0]; idx++) {
        if (strcmp(type->text, words[idx].word) == 0) {
            return &words[idx];
        }
    }
    return starts(type, "enum ") ? &enumeration : NULL;
}

static type_facts_t plain_facts(const type_text_t *type, uint32_t size)
{
    type_facts_t facts = {0};
    facts.key = key_of(type->text, type->length);
    facts.truth = strcmp(type->text, "_Bool") == 0;
    facts.nothing = strcmp(type->text, "void") == 0;
    facts.size = size;
    facts.align = size;
    return facts;
}

static type_facts_t function_facts(const type_text_t *type)
{
    type_facts_t facts = plain_facts(type, 1U);
    facts.function = true;
    return facts;
}

static type_facts_t alias_facts(uint32_t unit, const type_text_t *type, uint32_t depth)
{
    uint32_t name = tree_name_find(type->text);
    const slot_t *slot = name == TREE_NONE ? NULL : find_slot(name, unit, SPACE_TYPEDEF);
    type_text_t inner = *type;
    bool constant = false;
    if (slot == NULL || slot->name == TREE_NONE || slot->twice) {
        return unclear_facts(type);
    }
    if (open_alias(unit, &inner, &constant)) {
        type_facts_t facts = facts_of_text(unit, &inner, depth + 1U);
        facts.constant = facts.constant || constant;
        return facts;
    }
    const tree_node_t *alias = tree_node(slot->node);
    if (alias->ref != TREE_NONE && tree_node(alias->ref)->kind == TREE_RECORD) {
        return record_facts(unit, type, alias->ref, depth);
    }
    type_facts_t facts = plain_facts(type, 4U);
    facts.unclear = alias->type != TYPE_ENUM;
    return facts;
}

static type_facts_t array_facts(uint32_t unit, type_text_t *type, uint32_t depth)
{
    uint64_t count = count_elements(type);
    cut_end(type, type->length - (size_t)(strchr(type->text, '[') - type->text));
    type_facts_t facts = facts_of_text(unit, type, depth + 1U);
    facts.size *= count;
    return facts;
}

static type_facts_t bare_facts(uint32_t unit, type_text_t *type, uint32_t depth)
{
    const plain_type_t *plain = plain_type(type);
    if (type->length == 0U || depth > (uint32_t)DEPTH_MAX) {
        return unclear_facts(type);
    }
    char sign = inner_sign(type);
    if (sign == '(') {
        return function_facts(type);
    }
    if (sign != '\0' || ends(type, "*")) {
        return pointer_facts(unit, type, depth);
    }
    if (ends(type, "]")) {
        return array_facts(unit, type, depth);
    }
    if (nameless(type)) {
        return starts(type, "enum ") ? plain_facts(type, 4U) : unclear_facts(type);
    }
    if (ends(type, ")")) {
        return function_facts(type);
    }
    if (plain != NULL) {
        return plain_facts(type, plain->size);
    }
    bool tagged = starts(type, "struct ") || starts(type, "union ");
    return tagged ? tagged_facts(unit, type, depth) : alias_facts(unit, type, depth);
}

static type_facts_t facts_of_text(uint32_t unit, const type_text_t *given, uint32_t depth)
{
    type_text_t type = *given;
    bool constant = false;
    cut_qualifiers(&type, &constant);
    type_facts_t facts = bare_facts(unit, &type, depth);
    facts.constant = facts.constant || constant;
    return facts;
}

type_facts_t type_facts_of(uint32_t unit, uint32_t type_text)
{
    type_text_t type;
    (void)read_type(type_text, &type);
    return facts_of_text(unit, &type, 0U);
}

static uint32_t record_before(uint32_t node)
{
    uint32_t record = TREE_NONE;
    uint32_t parent = tree_node(node)->parent;
    for (uint32_t child = parent == TREE_NONE ? node : tree_node(parent)->first; child != node; child = tree_node(child)->next) {
        record = tree_node(child)->kind == TREE_RECORD ? child : record;
    }
    return record;
}

type_facts_t type_facts_object(uint32_t node)
{
    uint32_t unit = tree_unit_of(node);
    type_text_t type;
    if (!read_type(tree_node(node)->text, &type) || !nameless(&type)) {
        return facts_of_text(unit, &type, 0U);
    }
    bool constant = false;
    cut_qualifiers(&type, &constant);
    type_facts_t facts = field_facts(unit, node, record_before(node), 0U);
    facts.constant = facts.constant || constant || starts(&type, "const ");
    return facts;
}

type_facts_t type_facts_pointee(uint32_t unit, uint32_t type_text)
{
    type_text_t type;
    bool ignored = false;
    (void)read_type(type_text, &type);
    cut_qualifiers(&type, &ignored);
    for (uint32_t step = 0U; step < (uint32_t)DEPTH_MAX && open_alias(unit, &type, &ignored); step++) {
    }
    return cut_pointer(&type) ? facts_of_text(unit, &type, 0U) : unclear_facts(&type);
}

static bool enum_named(uint32_t unit, const type_text_t *type)
{
    uint32_t name = tree_name_find(type->text);
    const slot_t *slot = name == TREE_NONE ? NULL : find_slot(name, unit, SPACE_TYPEDEF);
    if (starts(type, "enum ")) {
        return true;
    }
    if (slot == NULL || slot->name == TREE_NONE || slot->twice) {
        return false;
    }
    const tree_node_t *alias = tree_node(slot->node);
    return alias->type == TYPE_ENUM || (alias->ref != TREE_NONE && strcmp(tree_name(tree_node(alias->ref)->word), "EnumDecl") == 0);
}

static uint32_t record_named(uint32_t unit, const type_text_t *type)
{
    bool tagged = starts(type, "struct ") || starts(type, "union ");
    uint32_t name = tree_name_find(tagged ? strchr(type->text, ' ') + 1 : type->text);
    const slot_t *slot = name == TREE_NONE ? NULL : find_slot(name, unit, tagged ? SPACE_RECORD : SPACE_TYPEDEF);
    if (slot == NULL || slot->name == TREE_NONE || slot->twice) {
        return TREE_NONE;
    }
    uint32_t record = tagged ? slot->node : tree_node(slot->node)->ref;
    return record != TREE_NONE && tree_node(record)->kind == TREE_RECORD ? record : TREE_NONE;
}

/* `int (*const)(void)` is a pointer like any other, and so is `int (*const *)(void)`. */
static void drop_inner_const(type_text_t *type)
{
    static const char word[] = "(*const";
    char *place;
    while ((place = strstr(type->text, word)) != NULL) {
        const char *rest = place + sizeof word - 1U;
        rest += *rest == ' ' ? 1 : 0;
        type->length -= (size_t)(rest - place) - 2U;
        memmove(place + 2U, rest, strlen(rest) + 1U);
    }
}

/* `int (**)(void)` leads to `int (*)(void)`. */
static bool cut_inner_star(type_text_t *type)
{
    char *place = strstr(type->text, "(**");
    if (place == NULL) {
        return false;
    }
    memmove(place + 1U, place + 2U, strlen(place + 2U) + 1U);
    type->length--;
    return true;
}

static bool open_row(type_text_t *type, type_root_t *root)
{
    char *open = strchr(type->text, '[');
    root->endless = root->endless || open[1] < '0' || open[1] > '9' || open[1U + strspn(open + 1, "0123456789")] != ']';
    cut_end(type, type->length - (size_t)(open - type->text));
    return true;
}

/* One step to what a type is made of; false when there is none. */
static bool open_shape(type_text_t *type, type_root_t *root)
{
    drop_inner_const(type);
    if (cut_inner_star(type)) {
        root->pointed = true;
        return true;
    }
    char sign = inner_sign(type);
    root->function = sign == '(' || (sign == '[' && strchr(type->text, ')') != NULL);
    if (root->function) {
        root->pointed = sign == '[';
        return false;
    }
    if (sign != '\0' || ends(type, "*")) {
        root->pointed = true;
        return cut_pointer(type);
    }
    if (ends(type, "]")) {
        return open_row(type, root);
    }
    root->function = ends(type, ")") && !nameless(type) && (strstr(type->text, " (") != NULL || strstr(type->text, "*(") != NULL);
    return false;
}

static bool open_step(uint32_t unit, type_text_t *type, type_root_t *root)
{
    bool ignored = false;
    cut_qualifiers(type, &ignored);
    return open_alias(unit, type, &ignored) || open_shape(type, root);
}

bool type_facts_root(uint32_t unit, uint32_t type_text, type_root_t *root)
{
    static type_text_t type;
    type_root_t fresh = {"", false, false, false, false, TREE_NONE};
    *root = fresh;
    if (!read_type(type_text, &type)) {
        return false;
    }
    uint32_t step = 0U;
    while (step < (uint32_t)DEPTH_MAX && open_step(unit, &type, root)) {
        step++;
    }
    root->word = type.text;
    root->choice = !root->function && enum_named(unit, &type);
    root->record = root->function ? TREE_NONE : record_named(unit, &type);
    return step < (uint32_t)DEPTH_MAX;
}

bool type_facts_open(const type_facts_t *facts)
{
    return facts->address || facts->truth || facts->strict || facts->unclear || facts->function || facts->gaps;
}

bool type_facts_clash(const type_facts_t *left, const type_facts_t *right)
{
    return left->key != right->key && (type_facts_open(left) || type_facts_open(right));
}

static void drop_const(type_text_t *type)
{
    char *word;
    while ((word = strstr(type->text, "const")) != NULL) {
        memmove(word, word + 5U, strlen(word + 5U) + 1U);
    }
    size_t kept = 0U;
    for (size_t pos = 0U; type->text[pos] != '\0'; pos++) {
        if (type->text[pos] != ' ') {
            type->text[kept++] = type->text[pos];
        }
    }
    type->text[kept] = '\0';
    type->length = kept;
}

bool type_facts_only_adds_const(uint32_t from_text, uint32_t to_text)
{
    type_text_t from;
    type_text_t to;
    if (!read_type(from_text, &from) || !read_type(to_text, &to)) {
        return false;
    }
    type_text_t target = to;
    bool constant = false;
    bool ignored = false;
    cut_qualifiers(&target, &ignored);
    if (!cut_pointer(&target)) {
        return false;
    }
    cut_qualifiers(&target, &constant);
    drop_const(&from);
    drop_const(&to);
    return constant && strcmp(from.text, to.text) == 0;
}

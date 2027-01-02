#include "links.h"

#include "tree.h"
#include "type_facts.h"

#include <string.h>

enum { NAMES_MAX = 1U << 16 };

typedef struct {
    uint32_t name;
    uint32_t unit;
    uint32_t flags;
    bool record;
    type_facts_t facts;
} shared_t;

static shared_t g_shared[NAMES_MAX];

static uint64_t mixed(uint64_t key, uint64_t more)
{
    return (key ^ more) * 1099511628211ULL + 0x9e3779b97f4a7c15ULL;
}

static uint64_t text_key(const char *text, size_t length)
{
    uint64_t key = 1469598103934665603ULL;
    for (size_t pos = 0U; pos < length; pos++) {
        key = (key ^ (uint64_t)(unsigned char)text[pos]) * 1099511628211ULL;
    }
    return key;
}

/* The types of the parameters and the text of the result. */
static uint64_t function_key(uint32_t unit, uint32_t function)
{
    const char *text = tree_name(tree_node(function)->text);
    const char *end = strchr(text, '(');
    uint64_t key = text_key(text, end == NULL ? strlen(text) : (size_t)(end - text));
    for (uint32_t child = tree_node(function)->first; child != TREE_NONE; child = tree_node(child)->next) {
        const tree_node_t *item = tree_node(child);
        key = item->kind == TREE_PARAMETER ? mixed(key, type_facts_of(unit, item->text).key) : key;
    }
    return key;
}

static type_facts_t facts_of_node(uint32_t unit, uint32_t node)
{
    if (tree_node(node)->kind == TREE_RECORD) {
        return type_facts_record(unit, node);
    }
    if (tree_node(node)->kind == TREE_VARIABLE) {
        return type_facts_of(unit, tree_node(node)->text);
    }
    type_facts_t facts = {0};
    facts.key = function_key(unit, node);
    return facts;
}

static bool for_other_files(uint32_t node)
{
    const tree_node_t *item = tree_node(node);
    bool record = item->kind == TREE_RECORD && item->first != TREE_NONE && tree_node(item->first)->kind != TREE_IGNORED;
    bool variable = item->kind == TREE_VARIABLE && (item->flags & (TREE_FILE_SCOPE | TREE_EXTERN)) != 0U;
    return (record || variable || item->kind == TREE_FUNCTION) && item->name != TREE_NONE && tree_in_product(node) &&
           (item->flags & TREE_STATIC) == 0U;
}

static shared_t *find_shared(uint32_t name, bool record)
{
    uint32_t slot = (name * 2654435761U >> 7U) & ((uint32_t)NAMES_MAX - 1U);
    for (uint32_t step = 0U; step < (uint32_t)NAMES_MAX; step++) {
        shared_t *shared = &g_shared[(slot + step) & ((uint32_t)NAMES_MAX - 1U)];
        if (shared->name == TREE_NONE || (shared->name == name && shared->record == record)) {
            return shared;
        }
    }
    return NULL;
}

/* Two files may each have a private struct of one name. They must not differ in what the prover and the compiler read differently. */
static bool differs(const shared_t *shared, const type_facts_t *facts, uint32_t flags)
{
    if (shared->record) {
        return type_facts_clash(&shared->facts, facts);
    }
    return shared->facts.key != facts->key || shared->facts.constant != facts->constant || shared->flags != flags;
}

/* A file that includes a header and defines the function has both declarations: the later one has the words of the first. */
static bool look_at(uint32_t node, uint32_t unit, views_report_t report)
{
    const tree_node_t *item = tree_node(node);
    bool record = item->kind == TREE_RECORD;
    shared_t *shared = find_shared(item->name, record);
    uint32_t flags = item->flags & (TREE_ALIGNED | TREE_ENDS);
    if (shared == NULL) {
        return false;
    }
    if (shared->name != TREE_NONE && shared->unit == unit) {
        shared->flags |= flags;
        return true;
    }
    type_facts_t facts = facts_of_node(unit, node);
    if (shared->name == TREE_NONE) {
        shared_t fresh = {item->name, unit, flags, record, facts};
        *shared = fresh;
    } else if (differs(shared, &facts, flags)) {
        report(node, REFUSE_LINK, tree_name(item->name));
    }
    return true;
}

bool links_check(views_report_t report, const char **error)
{
    memset(g_shared, 0xff, sizeof g_shared);
    for (uint32_t unit = 0U; unit < tree_unit_count(); unit++) {
        for (uint32_t node = tree_unit(unit)->first; node < tree_unit_end(unit); node++) {
            if (for_other_files(node) && !look_at(node, unit, report)) {
                *error = "too many names for the check of declarations";
                return false;
            }
        }
    }
    return true;
}

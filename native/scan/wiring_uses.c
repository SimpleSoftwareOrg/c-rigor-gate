#include "wiring.h"

static const char application_word[] = "ev_application";
static const char *const typeof_words[] = {"typeof", "__typeof__", "__typeof", "typeof_unqual", "__typeof_unqual__", "__typeof_unqual"};

struct application_names {
    const struct wiring_scan *scan;
    const struct catalog_source *source;
    struct list declared;
};

static bool is_struct_body(const struct catalog_source *source, size_t index)
{
    size_t open = index;
    size_t depth = 0;
    while (open > 0) {
        open--;
        if (catalog_token_is(source, open, "}")) {
            depth++;
        } else if (catalog_token_is(source, open, "{") && depth-- == 0) {
            break;
        }
    }
    bool tagged = catalog_token_kind_is(source, open - 1, CATALOG_NAME) && catalog_token_is(source, open - 2, "struct");
    return catalog_token_is(source, open, "{") && (catalog_token_is(source, open - 1, "struct") || tagged);
}

static bool ends_plainly(const struct catalog_source *source, size_t open)
{
    size_t after = catalog_matching(source, open) + 1;
    bool named = catalog_token_is(source, after, application_word) && catalog_token_is(source, after + 1, ";");
    return catalog_token_is(source, after, ";") || named;
}

static bool is_tag(const struct catalog_source *source, size_t start, size_t index)
{
    bool defining = start < index && catalog_token_is(source, index + 1, "{") && ends_plainly(source, index + 1);
    bool declared = start < index && catalog_token_is(source, start - 1, "typedef") && catalog_token_is(source, index + 1, application_word) &&
                    catalog_token_is(source, index + 2, ";");
    return defining || declared;
}

static bool is_contract(const struct catalog_source *source, size_t start, size_t index)
{
    bool closing = catalog_token_is(source, index - 1, "}") && catalog_token_is(source, index + 1, ";");
    bool named = catalog_token_is(source, index - 1, application_word) && catalog_token_is(source, index - 2, "struct") &&
                 catalog_token_is(source, index - 3, "typedef") && catalog_token_is(source, index + 1, ";");
    return closing || named || is_tag(source, start, index);
}

static bool is_pointer_declarator(const struct catalog_source *source, size_t index, size_t *name)
{
    *name = index + 2;
    if (!catalog_token_is(source, index + 1, "*")) {
        return false;
    }
    *name += catalog_token_is(source, *name, "const") ? 1 : 0;
    return catalog_token_kind_is(source, *name, CATALOG_NAME);
}

static bool is_reference(const struct catalog_unit *owner, size_t start, size_t index, size_t *name)
{
    const struct catalog_source *source = &owner->source;
    if (!catalog_token_is(source, start - 1, "const") || !is_pointer_declarator(source, index, name)) {
        return false;
    }
    size_t after = *name + 1;
    bool parameter = (catalog_token_is(source, start - 2, "(") || catalog_token_is(source, start - 2, ",")) &&
                     (catalog_token_is(source, after, ")") || catalog_token_is(source, after, ","));
    bool member = owner->depths[index] > 0 && catalog_token_is(source, after, ";") && is_struct_body(source, start - 1);
    return parameter || member;
}

static bool is_extern(const struct catalog_source *source, size_t start, size_t index)
{
    return catalog_token_is(source, start - 1, "const") && catalog_token_is(source, start - 2, "extern") &&
           catalog_token_kind_is(source, index + 1, CATALOG_NAME) && catalog_token_is(source, index + 2, ";");
}

static size_t start_of(const struct catalog_source *source, size_t index)
{
    return catalog_token_is(source, index - 1, "struct") ? index - 1 : index;
}

static bool allowed(struct wiring_scan *scan, size_t unit, size_t index)
{
    const struct catalog_unit *owner = &scan->catalog.units[unit];
    size_t start = start_of(&owner->source, index);
    size_t name = 0;
    if (wiring_is_object_at(scan, unit, index + 1)) {
        return start == index;
    }
    return is_contract(&owner->source, start, index) || is_extern(&owner->source, start, index) || is_reference(owner, start, index, &name);
}

static void collect_names(struct application_names *names, const struct catalog_unit *owner)
{
    for (size_t index = 0; index < names->source->count; index++) {
        if (!catalog_token_is(names->source, index, application_word)) {
            continue;
        }
        size_t start = start_of(names->source, index);
        size_t name = index + 1;
        if (is_extern(names->source, start, index) || is_reference(owner, start, index, &name)) {
            list_add_text(names->scan->catalog.work.arena, &names->declared, names->source->tokens[name].text);
        }
    }
}

static bool is_application_name(const struct application_names *names, struct text spelling)
{
    const struct wiring_object *objects = names->scan->objects.items;
    for (size_t object = 0; object < names->scan->objects.count; object++) {
        if (objects[object].kind == WIRING_APPLICATION && text_equal(objects[object].name, spelling)) {
            return true;
        }
    }
    for (size_t declared = 0; declared < names->declared.count; declared++) {
        if (text_equal(list_text(&names->declared, declared), spelling)) {
            return true;
        }
    }
    return false;
}

static bool names_application(const struct application_names *names, size_t from, size_t end)
{
    for (size_t index = from; index < end && index < names->source->count; index++) {
        if (is_application_name(names, names->source->tokens[index].text)) {
            return true;
        }
    }
    return false;
}

static bool is_typeof(const struct catalog_source *source, size_t index)
{
    for (size_t word = 0; word < sizeof typeof_words / sizeof typeof_words[0]; word++) {
        if (catalog_token_is(source, index, typeof_words[word])) {
            return true;
        }
    }
    return false;
}

static bool copies_application(const struct application_names *names, size_t index)
{
    const struct catalog_source *source = names->source;
    if (is_typeof(source, index) && catalog_token_is(source, index + 1, "(")) {
        return names_application(names, index + 2, catalog_matching(source, index + 1));
    }
    if (!catalog_token_is(source, index, "__auto_type")) {
        return false;
    }
    size_t end = index;
    while (end < source->count && !catalog_token_is(source, end, ";")) {
        end++;
    }
    return names_application(names, index + 1, end);
}

static void check_extern(struct wiring_scan *scan, size_t unit, size_t index)
{
    const struct catalog_source *source = &scan->catalog.units[unit].source;
    bool declared = catalog_token_is(source, index, application_word) && is_extern(source, start_of(source, index), index);
    if (declared && wiring_object_find(scan, unit, source->tokens[index + 1].text, WIRING_APPLICATION) == NULL) {
        wiring_finding(scan, "symbol-not-found", source->tokens[index + 1].text, wiring_span_text(scan, unit, (struct catalog_span){index - 2, index + 3}));
    }
}

void wiring_uses_check(struct wiring_scan *scan, size_t unit)
{
    const struct catalog_unit *owner = &scan->catalog.units[unit];
    struct application_names names = {scan, &owner->source, {NULL, 0, 0}};
    collect_names(&names, owner);
    for (size_t index = 0; index < owner->source.count; index++) {
        bool stray = catalog_token_is(&owner->source, index, application_word) ? !allowed(scan, unit, index) : copies_application(&names, index);
        if (stray) {
            struct catalog_span around = {index > 2 ? index - 2 : 0, index + 3 < owner->source.count ? index + 3 : owner->source.count};
            wiring_finding(scan, "declaration-form", text_of(application_word), wiring_span_text(scan, unit, around));
        }
        check_extern(scan, unit, index);
    }
}

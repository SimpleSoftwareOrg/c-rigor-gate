#include "structure_opened.h"

#include <string.h>

struct text_room {
    struct arena *arena;
    struct text *items;
    size_t count;
    size_t room;
};

struct opening {
    const struct structure_model *model;
    struct text_room records;
    struct text_room functions;
    struct text_room held;
    struct text_set defined;
    struct text_set outside;
};

static void add_text(struct text_room *texts, struct text value)
{
    if (texts->count == texts->room) {
        size_t wanted = texts->room * 2 + 64;
        struct text *fresh = arena_allocate(texts->arena, wanted * sizeof *fresh);
        if (texts->count > 0) {
            memcpy(fresh, texts->items, texts->count * sizeof *fresh);
        }
        texts->items = fresh;
        texts->room = wanted;
    }
    texts->items[texts->count++] = value;
}

static struct text_set set_of(const struct text_room *texts)
{
    struct text_set set = {NULL, 0};
    text_set_build(texts->arena, texts->items, texts->count, &set);
    return set;
}

static bool is_word_byte(char byte)
{
    return byte == '_' || (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9');
}

static size_t word_end(struct text text, size_t begin)
{
    size_t end = begin;
    while (end < text.length && is_word_byte(text.bytes[end])) {
        end++;
    }
    return end;
}

static void add_mentioned(struct text_room *records, struct text type)
{
    size_t begin = 0;
    while (begin < type.length) {
        size_t end = word_end(type, begin);
        struct text word = {type.bytes + begin, end - begin};
        bool record = text_is(word, "struct") || text_is(word, "union");
        size_t tag_end = record && end < type.length ? word_end(type, end + 1) : end;
        if (record && tag_end > end + 1) {
            add_text(records, (struct text){type.bytes + begin, tag_end - begin});
        }
        begin = end > begin ? end : begin + 1;
    }
}

static bool is_linked_name(const struct structure_fact *fact)
{
    return text_is(fact->kind, "function") || text_is(fact->kind, "object");
}

typedef void visit_fact(struct opening *opening, const struct structure_fact *fact, struct text_room *into);

static void visit_links(struct opening *opening, visit_fact *visit, struct text_room *into)
{
    const struct structure_model *model = opening->model;
    for (size_t i = 0; i < model->graded_count; i++) {
        for (size_t j = 0; j < model->graded[i]->unit_count; j++) {
            const struct structure_facts *links = &model->graded[i]->units[j].linked;
            for (size_t link = 0; link < links->count; link++) {
                visit(opening, &links->items[link], into);
            }
        }
    }
}

static void note_defined(struct opening *opening, const struct structure_fact *fact, struct text_room *into)
{
    (void)opening;
    if (is_linked_name(fact) && fact->flag) {
        add_text(into, fact->name);
    }
}

static void note_outside(struct opening *opening, const struct structure_fact *fact, struct text_room *into)
{
    if (is_linked_name(fact) && !fact->flag && !text_set_has(&opening->defined, fact->name)) {
        add_text(into, fact->file);
    }
}

static void note_named(struct opening *opening, const struct structure_fact *fact, struct text_room *into)
{
    if (text_set_has(&opening->outside, fact->file)) {
        add_mentioned(into, fact->target);
        if (text_is(fact->kind, "function")) {
            add_text(&opening->functions, fact->name);
        }
    }
}

static void add_all(struct text_room *texts, const struct structure_names *names)
{
    for (size_t i = 0; i < names->count; i++) {
        add_text(texts, names->items[i]);
    }
}

static void add_written(struct opening *opening)
{
    const struct structure_model *model = opening->model;
    for (size_t i = 0; i < model->graded_count; i++) {
        for (size_t j = 0; j < model->graded[i]->unit_count; j++) {
            const struct structure_unit *unit = &model->graded[i]->units[j];
            add_all(&opening->records, &unit->opened_records);
            add_all(&opening->held, &unit->held_records);
            add_all(&opening->functions, &unit->called_outside);
        }
    }
}

static struct text_set with_held(struct opening *opening)
{
    struct text_set records = set_of(&opening->records);
    size_t before = 0;
    while (before != records.count) {
        before = records.count;
        for (size_t i = 0; i + 1 < opening->held.count; i += 2) {
            if (text_set_has(&records, opening->held.items[i]) && !text_set_has(&records, opening->held.items[i + 1])) {
                add_text(&opening->records, opening->held.items[i + 1]);
            }
        }
        records = set_of(&opening->records);
    }
    return records;
}

void structure_opened_collect(const struct structure_model *model, struct structure_opened *opened)
{
    struct text_room empty = {model->arena, NULL, 0, 0};
    struct opening opening = {model, empty, empty, empty, {NULL, 0}, {NULL, 0}};
    struct text_room names = empty;
    struct text_room files = empty;
    visit_links(&opening, note_defined, &names);
    opening.defined = set_of(&names);
    visit_links(&opening, note_outside, &files);
    opening.outside = set_of(&files);
    visit_links(&opening, note_named, &opening.records);
    add_written(&opening);
    opened->records = with_held(&opening);
    opened->functions = set_of(&opening.functions);
    opened->all = text_set_has(&opened->records, text_of("?"));
}

bool structure_site_opened(const struct structure_opened *opened, const struct structure_site *site)
{
    bool open = opened->all || site->kept.count == 0;
    for (size_t i = 0; i < site->kept.count && !open; i++) {
        open = text_set_has(&opened->records, site->kept.items[i]);
    }
    return open;
}

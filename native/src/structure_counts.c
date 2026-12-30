#include "structure_decide.h"

#include <string.h>

enum answer { ANSWER_WITHIN, ANSWER_MINUS, ANSWER_BODILESS, ANSWER_UNSHOWN, ANSWER_PAST };
enum { CHAIN_LIMIT = 32, QUESTION_LIMIT = 65536, HELD_BITS = 64, DECIMAL = 10, FIRST_SHELVES = 1024 };

struct count_ask {
    size_t node;
    unsigned long long held;
    size_t room;
};

struct count_memory {
    struct count_ask asked;
    enum answer answer;
    size_t calls;
    size_t unshown_loop;
    unsigned long long unshown_at;
    struct text open;
    bool active;
    struct count_memory *next;
};

struct count_judge {
    struct structure_model *model;
    struct count_memory **shelves;
    size_t shelf_count;
    size_t loop;
    size_t questions;
    size_t length;
    size_t calls;
    enum answer open_answer;
    struct text open;
};

static struct text after(struct text word, size_t start)
{
    return (struct text){word.bytes + start, word.length - start};
}

static size_t take_number(struct text *word)
{
    size_t number = 0;
    size_t used = 0;
    while (used < word->length && word->bytes[used] >= '0' && word->bytes[used] <= '9') {
        number = number * DECIMAL + (size_t)(word->bytes[used++] - '0');
    }
    *word = after(*word, used);
    return number;
}

static bool has_place(unsigned long long held, size_t place)
{
    return place < HELD_BITS && (held >> place & 1ULL) != 0;
}

static unsigned long long held_by(struct text listed, unsigned long long held)
{
    unsigned long long places = 0;
    while (listed.length > 0) {
        size_t place = take_number(&listed);
        bool follows = listed.length > 0 && listed.bytes[0] == '=';
        listed = follows ? after(listed, 1) : listed;
        bool given = !follows || has_place(held, take_number(&listed));
        places |= given && place < HELD_BITS ? 1ULL << place : 0;
        listed = after(listed, listed.length > 0 ? 1 : 0);
    }
    return places;
}

static enum answer worse(enum answer left, enum answer right)
{
    return left > right ? left : right;
}

static enum answer ask(struct count_judge *judge, const struct count_ask *asked, const struct structure_fact *fact);

static enum answer called_answer(struct count_judge *judge, const struct count_ask *inside, const struct structure_fact *row)
{
    enum answer answer = ask(judge, inside, row);
    return answer == ANSWER_MINUS && text_is(row->kind, "call") ? ANSWER_UNSHOWN : answer;
}

static bool gives_unsigned(const struct structure_function *func)
{
    if (func->type == NULL || !text_starts_with(*func->type, text_of("unsigned_"))) {
        return false;
    }
    size_t space = 0;
    while (space < func->type->length && func->type->bytes[space] != ' ') {
        space++;
    }
    return space + 2 < func->type->length && func->type->bytes[space + 1] == '(';
}

static enum answer row_answer(struct count_judge *judge, const struct count_ask *inside, const struct structure_fact *row)
{
    struct text position = row->scope;
    if (text_is(row->kind, "call") || text_is(row->kind, "signed")) {
        enum answer answer = called_answer(judge, inside, row);
        const struct structure_function *func = judge->model->nodes[inside->node].func;
        bool absorbed = answer == ANSWER_MINUS && text_is(row->kind, "signed") && gives_unsigned(func);
        return absorbed ? ANSWER_WITHIN : answer;
    }
    if (text_is(row->kind, "given")) {
        return has_place(inside->held, take_number(&position)) ? ANSWER_WITHIN : ANSWER_UNSHOWN;
    }
    if (text_is(row->kind, "minus")) {
        return ANSWER_MINUS;
    }
    return text_is(row->kind, "within") ? ANSWER_WITHIN : ANSWER_PAST;
}

static void note_open(struct count_judge *judge, enum answer answer, struct text name)
{
    if (answer > ANSWER_MINUS && (judge->open.length == 0 || answer > judge->open_answer)) {
        judge->open = name;
        judge->open_answer = answer;
    }
}

static enum answer body_answer(struct count_judge *judge, const struct count_ask *inside)
{
    const struct structure_function *func = judge->model->nodes[inside->node].func;
    enum answer answer = ANSWER_WITHIN;
    size_t found = 0;
    for (size_t i = 0; answer != ANSWER_PAST && i < func->count_results.count; i++) {
        struct text about = func->count_results.items[i].name;
        if (take_number(&about) == inside->room) {
            answer = worse(answer, row_answer(judge, inside, &func->count_results.items[i]));
            found++;
        }
    }
    answer = found == 0 ? ANSWER_UNSHOWN : answer;
    note_open(judge, answer, func->name);
    return answer;
}

static size_t ask_shelf(const struct count_judge *judge, const struct count_ask *asked)
{
    unsigned long long key[3] = {asked->node, asked->room, asked->held};
    struct text bytes = {(const char *)key, sizeof key};
    return json_key_hash(bytes) % judge->shelf_count;
}

static struct count_memory *remembered(struct count_judge *judge, const struct count_ask *asked)
{
    size_t shelf = ask_shelf(judge, asked);
    struct count_memory *memory = judge->shelves[shelf];
    while (memory != NULL && (memory->asked.node != asked->node || memory->asked.room != asked->room || memory->asked.held != asked->held)) {
        memory = memory->next;
    }
    if (memory == NULL) {
        memory = arena_allocate(judge->model->arena, sizeof *memory);
        *memory = (struct count_memory){*asked, ANSWER_UNSHOWN, 0, 0, 0, text_of(""), false, judge->shelves[shelf]};
        judge->shelves[shelf] = memory;
    }
    return memory;
}

static void apply_cached(struct count_judge *judge, enum answer answer, size_t calls, struct text open)
{
    judge->calls = calls > judge->calls ? calls : judge->calls;
    note_open(judge, answer, open);
}

static bool cached_answer(struct count_judge *judge, const struct count_memory *memory, enum answer *answer)
{
    bool fits = judge->length + memory->calls <= CHAIN_LIMIT;
    if (memory->calls > 0 && memory->answer != ANSWER_UNSHOWN && fits) {
        apply_cached(judge, memory->answer, memory->calls, memory->open);
        *answer = memory->answer;
        return true;
    }
    bool unshown = memory->unshown_loop == judge->loop && ((memory->unshown_at >> judge->length) & 1ULL) != 0;
    if (unshown) {
        apply_cached(judge, ANSWER_UNSHOWN, CHAIN_LIMIT - judge->length, memory->open);
        *answer = ANSWER_UNSHOWN;
        return true;
    }
    return false;
}

static void record_answer(struct count_judge *judge, struct count_memory *memory, enum answer answer, size_t depth)
{
    if (answer == ANSWER_UNSHOWN) {
        if (memory->unshown_loop != judge->loop) {
            memory->unshown_loop = judge->loop;
            memory->unshown_at = 0;
        }
        memory->unshown_at |= 1ULL << judge->length;
        memory->open = memory->open.length == 0 ? judge->open : memory->open;
    } else if (memory->answer != ANSWER_PAST || (answer == ANSWER_PAST && depth < memory->calls)) {
        memory->answer = answer;
        memory->calls = depth;
        memory->open = answer > ANSWER_MINUS ? judge->open : memory->open;
    }
}

static enum answer learn(struct count_judge *judge, struct count_memory *memory)
{
    size_t outer = judge->calls;
    memory->active = true;
    judge->calls = 0;
    judge->length++;
    enum answer answer = body_answer(judge, &memory->asked);
    judge->length--;
    size_t depth = judge->calls + 1;
    memory->active = false;
    record_answer(judge, memory, answer, depth);
    judge->calls = depth > outer ? depth : outer;
    return answer;
}

static enum answer callee_answer(struct count_judge *judge, const struct count_ask *asked)
{
    if (judge->questions++ >= QUESTION_LIMIT || judge->length == CHAIN_LIMIT) {
        return ANSWER_UNSHOWN;
    }
    struct count_memory *memory = remembered(judge, asked);
    if (memory->active) {
        return ANSWER_UNSHOWN;
    }
    enum answer answer = ANSWER_WITHIN;
    return cached_answer(judge, memory, &answer) ? answer : learn(judge, memory);
}

static enum answer ask(struct count_judge *judge, const struct count_ask *asked, const struct structure_fact *fact)
{
    const struct structure_node *node = &judge->model->nodes[asked->node];
    struct count_ask inside = {0, held_by(fact->linkage, asked->held), 0};
    struct text position = fact->scope;
    inside.room = take_number(&position);
    enum answer answer = ANSWER_WITHIN;
    size_t bodies = 0;
    for (size_t i = 0; i < node->module_count; i++) {
        struct structure_resolved resolved = structure_resolve(judge->model, fact->target, node->modules[i]);
        for (size_t j = 0; j < resolved.count; j++) {
            inside.node = structure_resolved_at(&resolved, j);
            answer = worse(answer, callee_answer(judge, &inside));
            bodies++;
        }
    }
    return bodies == 0 ? ANSWER_BODILESS : answer;
}

static bool is_same_loop(const struct structure_fact *left, const struct structure_fact *right)
{
    bool here = text_equal(left->file, right->file) && structure_line_compare(left->line, right->line) == 0;
    return here && text_equal(left->name, right->name) && text_equal(left->from, right->from);
}

static enum answer loop_answer(struct count_judge *judge, size_t node, const struct structure_fact *fact)
{
    struct count_ask asked = {node, 0, 0};
    if (text_is(fact->kind, "signed")) {
        enum answer answer = ask(judge, &asked, fact);
        return answer == ANSWER_MINUS ? ANSWER_WITHIN : answer;
    }
    if (text_is(fact->kind, "call")) {
        return called_answer(judge, &asked, fact);
    }
    return text_is(fact->kind, "within") ? ANSWER_WITHIN : ANSWER_UNSHOWN;
}

static void emit(struct count_judge *judge, size_t node, const struct structure_fact *loop, enum answer answer)
{
    struct structure_model *model = judge->model;
    bool excused = answer == ANSWER_BODILESS && !model->whole;
    const char *rule = answer == ANSWER_PAST ? "count-past-room" : "count-not-shown";
    const char *why = answer == ANSWER_BODILESS ? "no body" : answer == ANSWER_PAST ? "counts on" : "not shown";
    struct json_value *finding = structure_finding(model, rule, excused ? SEVERITY_INFO : SEVERITY_ERROR);
    structure_put(model, finding, "module", model->graded[model->nodes[node].modules[0]]->label);
    structure_put(model, finding, "file", loop->file);
    structure_put_value(model, finding, "line", loop->line);
    structure_put(model, finding, "name", loop->name);
    structure_put(model, finding, "callee", loop->from);
    structure_put(model, finding, "open", judge->open.length > 0 ? judge->open : loop->from);
    structure_put(model, finding, "why", text_of(why));
}

static size_t judge_loop(struct count_judge *judge, size_t node, size_t first)
{
    const struct structure_facts *loops = &judge->model->nodes[node].func->count_loops;
    struct structure_counts *counts = &judge->model->counts;
    enum answer answer = ANSWER_WITHIN;
    size_t next = first;
    judge->open = text_of("");
    judge->open_answer = ANSWER_WITHIN;
    judge->questions = 0;
    judge->loop++;
    while (next < loops->count && is_same_loop(&loops->items[first], &loops->items[next])) {
        answer = worse(answer, loop_answer(judge, node, &loops->items[next++]));
    }
    counts->seen++;
    counts->within += answer == ANSWER_WITHIN ? 1 : 0;
    counts->past += answer == ANSWER_PAST ? 1 : 0;
    if (answer != ANSWER_WITHIN) {
        emit(judge, node, &loops->items[first], answer);
    }
    return next;
}

static void unread_finding(struct structure_model *model, size_t node)
{
    const struct structure_function *func = model->nodes[node].func;
    struct json_value *finding = structure_finding(model, "count-loop-unread", SEVERITY_ERROR);
    structure_put(model, finding, "module", model->graded[model->nodes[node].modules[0]]->label);
    structure_put(model, finding, "file", func->plain_loops.items[0].file);
    structure_put_value(model, finding, "line", func->plain_loops.items[0].line);
    structure_put(model, finding, "function", func->name);
}

void structure_count_findings(struct structure_model *model)
{
    struct count_judge *judge = arena_allocate(model->arena, sizeof *judge);
    *judge = (struct count_judge){.model = model, .shelf_count = model->node_count + FIRST_SHELVES};
    judge->shelves = arena_allocate(model->arena, judge->shelf_count * sizeof(struct count_memory *));
    memset(judge->shelves, 0, judge->shelf_count * sizeof(struct count_memory *));
    model->counts = (struct structure_counts){0, 0, 0};
    for (size_t i = 0; i < model->node_count; i++) {
        const struct structure_function *func = model->nodes[i].func;
        for (size_t j = 0; j < func->count_loops.count;) {
            j = judge_loop(judge, i, j);
        }
        if (func->plain_loops.count > 0 && func->count_loops.count == 0) {
            unread_finding(model, i);
        }
    }
}

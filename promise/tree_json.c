#include "tree_json.h"

#include "tree_types.h"

#include <string.h>

enum { TREE_DEPTH_MAX = 1500, ID_SLOTS = 1U << 21 };

typedef struct {
    const char *text;
    size_t length;
    size_t pos;
    const char *error;
} reader_t;

typedef struct {
    uint64_t id;
    uint32_t node;
} id_slot_t;

typedef struct {
    tree_text_t kind;
    tree_text_t name;
    tree_text_t type;
    uint64_t id;
    bool has_begin;
    uint32_t begin;
    uint32_t end;
    uint64_t owned_tag;
    bool anonymous_enum;
    bool anonymous_record;
} fields_t;

typedef struct {
    uint32_t node;
    uint32_t last;
    uint32_t depth;
    fields_t fields;
} frame_t;

static id_slot_t g_ids[ID_SLOTS];
static uint32_t g_id_count;

static bool read_node(reader_t *reader, uint32_t parent, uint32_t *last, uint32_t depth, fields_t *outer);

static bool fail(reader_t *reader, const char *why)
{
    if (reader->error == NULL) {
        reader->error = why;
    }
    return false;
}

static id_slot_t *id_slot(uint64_t id)
{
    uint64_t mixed = (id >> 3U) * 0x9e3779b97f4a7c15ULL;
    size_t slot = (size_t)(mixed >> 43U) & ((size_t)ID_SLOTS - 1U);
    while (g_ids[slot].id != 0U && g_ids[slot].id != id) {
        slot = (slot + 1U) & ((size_t)ID_SLOTS - 1U);
    }
    return &g_ids[slot];
}

static bool remember_id(uint64_t id, uint32_t node)
{
    id_slot_t *slot = id_slot(id);
    if (slot->id == 0U) {
        if (g_id_count * 2U >= (uint32_t)ID_SLOTS) {
            return false;
        }
        g_id_count++;
    }
    slot->id = id;
    slot->node = node;
    return true;
}

static uint32_t find_id(uint64_t id)
{
    const id_slot_t *slot = id_slot(id);
    return slot->id == id && id != 0U ? slot->node : TREE_NONE;
}

static void skip_space(reader_t *reader)
{
    while (reader->pos < reader->length) {
        char sign = reader->text[reader->pos];
        if (sign != ' ' && sign != '\n' && sign != '\t' && sign != '\r') {
            return;
        }
        reader->pos++;
    }
}

static bool take(reader_t *reader, char sign)
{
    skip_space(reader);
    if (reader->pos < reader->length && reader->text[reader->pos] == sign) {
        reader->pos++;
        return true;
    }
    return false;
}

static bool read_string(reader_t *reader, tree_text_t *out)
{
    if (!take(reader, '"')) {
        return fail(reader, "the syntax tree is damaged");
    }
    size_t start = reader->pos;
    while (reader->pos < reader->length && reader->text[reader->pos] != '"') {
        reader->pos += reader->text[reader->pos] == '\\' ? 2U : 1U;
    }
    if (reader->pos >= reader->length) {
        return fail(reader, "the syntax tree is damaged");
    }
    out->text = reader->text + start;
    out->length = reader->pos - start;
    reader->pos++;
    return true;
}

static bool skip_scalar(reader_t *reader)
{
    size_t start = reader->pos;
    while (reader->pos < reader->length && strchr(",}] \n\r\t", reader->text[reader->pos]) == NULL) {
        reader->pos++;
    }
    return reader->pos > start || fail(reader, "the syntax tree is damaged");
}

static bool skip_nested(reader_t *reader)
{
    uint32_t depth = 0U;
    do {
        if (reader->pos >= reader->length) {
            return fail(reader, "the syntax tree is damaged");
        }
        char sign = reader->text[reader->pos];
        if (sign == '"') {
            tree_text_t ignored;
            if (!read_string(reader, &ignored)) {
                return false;
            }
            continue;
        }
        depth += (sign == '{' || sign == '[') ? 1U : 0U;
        depth -= (sign == '}' || sign == ']') ? 1U : 0U;
        reader->pos++;
    } while (depth > 0U);
    return true;
}

static bool skip_value(reader_t *reader)
{
    skip_space(reader);
    if (reader->pos >= reader->length) {
        return fail(reader, "the syntax tree is damaged");
    }
    char sign = reader->text[reader->pos];
    if (sign == '{' || sign == '[') {
        return skip_nested(reader);
    }
    tree_text_t ignored;
    return sign == '"' ? read_string(reader, &ignored) : skip_scalar(reader);
}

static bool read_key(reader_t *reader, tree_text_t *key)
{
    return read_string(reader, key) && (take(reader, ':') || fail(reader, "the syntax tree is damaged"));
}

/* The next key of an object, or false at its end; `reader->error` tells a damaged one. */
static bool next_key(reader_t *reader, bool *started, tree_text_t *key)
{
    if (take(reader, '}')) {
        return false;
    }
    if (*started && !take(reader, ',')) {
        return fail(reader, "the syntax tree is damaged");
    }
    *started = true;
    return read_key(reader, key);
}

static uint64_t hex_id(tree_text_t text)
{
    uint64_t value = 0U;
    for (size_t pos = 2U; pos < text.length; pos++) {
        char sign = text.text[pos];
        uint64_t digit = sign >= 'a' ? (uint64_t)(sign - 'a') + 10U : (uint64_t)(sign - '0');
        value = value * 16U + digit;
    }
    return value;
}

static bool read_id(reader_t *reader, uint64_t *out)
{
    tree_text_t text;
    if (!read_string(reader, &text)) {
        return false;
    }
    *out = hex_id(text);
    return true;
}

static bool read_true(reader_t *reader, bool *out)
{
    skip_space(reader);
    *out = reader->pos < reader->length && reader->text[reader->pos] == 't';
    return skip_scalar(reader);
}

static bool read_number(reader_t *reader, uint32_t *out)
{
    skip_space(reader);
    uint32_t value = 0U;
    while (reader->pos < reader->length && reader->text[reader->pos] >= '0' && reader->text[reader->pos] <= '9') {
        value = value * 10U + (uint32_t)(reader->text[reader->pos] - '0');
        reader->pos++;
    }
    *out = value;
    return true;
}

static bool read_begin(reader_t *reader, fields_t *fields)
{
    bool started = false;
    tree_text_t key;
    if (!take(reader, '{')) {
        return fail(reader, "the syntax tree is damaged");
    }
    while (next_key(reader, &started, &key)) {
        bool valid;
        if (tree_text_is(key, "offset")) {
            fields->has_begin = true;
            valid = read_number(reader, &fields->begin);
        } else {
            valid = skip_value(reader);
        }
        if (!valid) {
            return false;
        }
    }
    return reader->error == NULL;
}

/* The place after the last word. */
static bool read_end(reader_t *reader, fields_t *fields)
{
    bool started = false;
    tree_text_t key;
    if (!take(reader, '{')) {
        return fail(reader, "the syntax tree is damaged");
    }
    while (next_key(reader, &started, &key)) {
        uint32_t number = 0U;
        bool counted = tree_text_is(key, "offset") || tree_text_is(key, "tokLen");
        if (!(counted ? read_number(reader, &number) : skip_value(reader))) {
            return false;
        }
        fields->end += number;
    }
    return reader->error == NULL;
}

static bool read_edge(reader_t *reader, tree_text_t key, fields_t *fields)
{
    if (tree_text_is(key, "begin")) {
        return read_begin(reader, fields);
    }
    return tree_text_is(key, "end") ? read_end(reader, fields) : skip_value(reader);
}

static bool read_range(reader_t *reader, fields_t *fields)
{
    bool started = false;
    tree_text_t key;
    if (!take(reader, '{')) {
        return fail(reader, "the syntax tree is damaged");
    }
    while (next_key(reader, &started, &key)) {
        if (!read_edge(reader, key, fields)) {
            return false;
        }
    }
    return reader->error == NULL;
}

static bool read_type(reader_t *reader, fields_t *fields)
{
    bool started = false;
    bool desugared = false;
    tree_text_t key;
    if (!take(reader, '{')) {
        return fail(reader, "the syntax tree is damaged");
    }
    while (next_key(reader, &started, &key)) {
        bool canonical = tree_text_is(key, "desugaredQualType");
        bool wanted = canonical || (tree_text_is(key, "qualType") && !desugared);
        desugared = desugared || canonical;
        if (!(wanted ? read_string(reader, &fields->type) : skip_value(reader))) {
            return false;
        }
    }
    return reader->error == NULL;
}

static bool read_reference(reader_t *reader, frame_t *frame)
{
    bool started = false;
    tree_text_t key;
    if (!take(reader, '{')) {
        return fail(reader, "the syntax tree is damaged");
    }
    while (next_key(reader, &started, &key)) {
        bool valid;
        uint64_t id = 0U;
        if (tree_text_is(key, "id")) {
            valid = read_id(reader, &id);
            tree_node(frame->node)->ref = find_id(id);
        } else if (tree_text_is(key, "name")) {
            valid = read_string(reader, &frame->fields.name);
        } else {
            valid = skip_value(reader);
        }
        if (!valid) {
            return false;
        }
    }
    return reader->error == NULL;
}

static bool read_owned_tag(reader_t *reader, fields_t *outer)
{
    bool started = false;
    tree_text_t key;
    if (!take(reader, '{')) {
        return fail(reader, "the syntax tree is damaged");
    }
    while (next_key(reader, &started, &key)) {
        tree_text_t kind = {"", 0U};
        bool valid = tree_text_is(key, "id") ? read_id(reader, &outer->owned_tag) :
                     tree_text_is(key, "kind") ? read_string(reader, &kind) : skip_value(reader);
        if (!valid) {
            return false;
        }
        outer->anonymous_enum = outer->anonymous_enum || tree_text_is(kind, "EnumDecl");
        outer->anonymous_record = outer->anonymous_record || tree_text_is(kind, "RecordDecl");
    }
    return reader->error == NULL;
}

static bool keep_word(reader_t *reader, uint32_t *place, tree_text_t word)
{
    *place = tree_add_name(word.text, word.length);
    return *place != TREE_NONE || fail(reader, "the syntax tree has too many names");
}

static bool read_children(reader_t *reader, frame_t *frame)
{
    if (!take(reader, '[')) {
        return fail(reader, "the syntax tree is damaged");
    }
    if (take(reader, ']')) {
        return true;
    }
    do {
        if (!read_node(reader, frame->node, &frame->last, frame->depth + 1U, &frame->fields)) {
            return false;
        }
    } while (take(reader, ','));
    return take(reader, ']') || fail(reader, "the syntax tree is damaged");
}

static bool read_flag(reader_t *reader, tree_node_t *node, uint32_t flag)
{
    bool value = false;
    if (!read_true(reader, &value)) {
        return false;
    }
    node->flags |= value ? flag : 0U;
    return true;
}

static bool read_storage(reader_t *reader, tree_node_t *node)
{
    tree_text_t value;
    if (!read_string(reader, &value)) {
        return false;
    }
    bool fixed = tree_text_is(value, "static");
    bool outside = tree_text_is(value, "extern");
    node->flags |= fixed ? TREE_STATIC : 0U;
    node->flags |= outside ? TREE_EXTERN : 0U;
    return fixed || outside || keep_word(reader, &node->odd, value);
}

static bool read_tag_word(reader_t *reader, tree_node_t *node)
{
    tree_text_t value;
    if (!read_string(reader, &value)) {
        return false;
    }
    node->flags |= tree_text_is(value, "union") ? TREE_UNION : 0U;
    return true;
}

/* A label and each jump to it have one word. */
static bool tells_act(tree_text_t key)
{
    return tree_text_is(key, "opcode") || tree_text_is(key, "castKind") || tree_text_is(key, "declId") || tree_text_is(key, "targetLabelDeclId");
}

static bool read_operation(reader_t *reader, tree_text_t key, frame_t *frame)
{
    tree_node_t *node = tree_node(frame->node);
    tree_text_t value;
    if (!read_string(reader, &value)) {
        return false;
    }
    if (tree_text_is(key, "opcode")) {
        node->op = (uint8_t)tree_op_of(value, (tree_kind_t)node->kind);
        node->flags |= tree_text_is(value, "!=") ? TREE_UNEQUAL : 0U;
        node->sign = value.length > 0U ? value.text[0] : ' ';
    } else if (tree_text_is(key, "castKind")) {
        node->cast = (uint8_t)tree_cast_of(value);
    }
    return keep_word(reader, &node->act, value);
}

static bool read_member(reader_t *reader, frame_t *frame)
{
    uint64_t id = 0U;
    if (!read_id(reader, &id)) {
        return false;
    }
    tree_node(frame->node)->ref = find_id(id);
    return true;
}

static bool read_kind(reader_t *reader, frame_t *frame)
{
    if (!read_string(reader, &frame->fields.kind)) {
        return false;
    }
    tree_node_t *node = tree_node(frame->node);
    node->kind = (uint8_t)tree_kind_of(frame->fields.kind);
    node->flags |= tree_text_is(frame->fields.kind, "ImplicitCastExpr") ? TREE_IMPLICIT : 0U;
    node->flags |= tree_text_is(frame->fields.kind, "TypedefDecl") ? TREE_TYPEDEF : 0U;
    node->flags |= tree_text_is(frame->fields.kind, "ConstantExpr") ? TREE_FIXED : 0U;
    node->flags |= tree_text_is(frame->fields.kind, "StringLiteral") ? TREE_STRING : 0U;
    node->flags |= tree_text_is(frame->fields.kind, "GotoStmt") ? TREE_JUMP : 0U;
    char loop = tree_loop_sign(frame->fields.kind);
    node->flags |= loop != '\0' ? TREE_LOOP : 0U;
    node->sign = loop;
    return keep_word(reader, &node->word, frame->fields.kind);
}

static bool read_own_id(reader_t *reader, frame_t *frame)
{
    if (!read_id(reader, &frame->fields.id)) {
        return false;
    }
    return remember_id(frame->fields.id, frame->node) || fail(reader, "the syntax tree is too large");
}

static bool read_literal_value(reader_t *reader, frame_t *frame)
{
    skip_space(reader);
    bool text = reader->pos < reader->length && reader->text[reader->pos] == '"';
    bool literal = tree_node(frame->node)->kind == TREE_LITERAL;
    if (text && (tree_node(frame->node)->flags & TREE_FIXED) != 0U) {
        tree_text_t value;
        return read_string(reader, &value) && keep_word(reader, &tree_node(frame->node)->act, value);
    }
    return text && literal ? read_string(reader, &frame->fields.name) : skip_value(reader);
}

/* The type that `sizeof` asks for. */
static bool read_asked_type(reader_t *reader, frame_t *frame)
{
    fields_t asked;
    memset(&asked, 0, sizeof asked);
    asked.type.text = "";
    return read_type(reader, &asked) && keep_word(reader, &tree_node(frame->node)->act, asked.type);
}

/* What these say is read elsewhere, or is the same for the prover and the compiler. Everything else is kept for allowed_c.h. */
static bool read_other(reader_t *reader, tree_text_t key, frame_t *frame)
{
    static const char *const words[] = {
        "loc", "isUsed", "isReferenced", "inherited", "mangledName", "init", "valueCategory", "value",
        "completeDefinition", "parentDeclContextId", "previousDecl", "isPostfix", "canOverflow", "computeLHSType", "computeResultType",
        "nonOdrUseReason", "nrvo", "hasElse", "variadic", "inline", "typeAliasDeclId", "decl", "size",
        "isPartOfExplicitCast", "foundReferencedDecl", "field", NULL
    };
    if (tree_text_is(key, "argType")) {
        return read_asked_type(reader, frame);
    }
    if (tree_text_is(key, "isImplicit") || tree_text_is(key, "implicit")) {
        return read_flag(reader, tree_node(frame->node), TREE_MADE);
    }
    for (size_t index = 0U; words[index] != NULL; index++) {
        if (tree_text_is(key, words[index])) {
            return skip_value(reader);
        }
    }
    return keep_word(reader, &tree_node(frame->node)->odd, key) && skip_value(reader);
}

static bool read_field(reader_t *reader, tree_text_t key, frame_t *frame)
{
    if (tree_text_is(key, "id")) {
        return read_own_id(reader, frame);
    }
    if (tree_text_is(key, "kind")) {
        return read_kind(reader, frame);
    }
    if (tree_text_is(key, "range")) {
        return read_range(reader, &frame->fields);
    }
    if (tree_text_is(key, "type")) {
        return read_type(reader, &frame->fields);
    }
    if (tree_text_is(key, "name")) {
        return read_string(reader, &frame->fields.name);
    }
    if (tells_act(key)) {
        return read_operation(reader, key, frame);
    }
    if (tree_text_is(key, "value")) {
        return read_literal_value(reader, frame);
    }
    if (tree_text_is(key, "referencedDecl") || (tree_text_is(key, "field") && tree_node(frame->node)->kind == TREE_INIT_LIST)) {
        return read_reference(reader, frame);
    }
    if (tree_text_is(key, "referencedMemberDecl")) {
        return read_member(reader, frame);
    }
    if (tree_text_is(key, "isArrow")) {
        return read_flag(reader, tree_node(frame->node), TREE_ARROW);
    }
    if (tree_text_is(key, "isBitfield")) {
        return read_flag(reader, tree_node(frame->node), TREE_BITS);
    }
    if (tree_text_is(key, "storageClass")) {
        return read_storage(reader, tree_node(frame->node));
    }
    if (tree_text_is(key, "tagUsed")) {
        return read_tag_word(reader, tree_node(frame->node));
    }
    if (tree_text_is(key, "ownedTagDecl")) {
        return read_owned_tag(reader, &frame->fields);
    }
    if (tree_text_is(key, "inner") || tree_text_is(key, "array_filler")) {
        return read_children(reader, frame);
    }
    return read_other(reader, key, frame);
}

static bool finish_alias(reader_t *reader, const fields_t *fields)
{
    if (!fields->anonymous_enum && !fields->anonymous_record) {
        return true;
    }
    tree_type_t type = TYPE_UNKNOWN;
    if (fields->anonymous_enum != fields->anonymous_record) {
        type = fields->anonymous_enum ? TYPE_ENUM : TYPE_RECORD;
    }
    return tree_types_alias(fields->name, type) || fail(reader, "too many types without a tag");
}

/* A typedef of a type without a tag leads to that type. */
static bool finish_type_text(reader_t *reader, tree_node_t *node, const fields_t *fields)
{
    if (node->kind == TREE_IGNORED || fields->type.length == 0U) {
        return true;
    }
    if ((node->flags & TREE_TYPEDEF) != 0U && fields->owned_tag != 0U) {
        node->ref = find_id(fields->owned_tag);
    }
    node->text = tree_add_name(fields->type.text, fields->type.length);
    return node->text != TREE_NONE || fail(reader, "the syntax tree has too many names");
}

static bool finish_node(reader_t *reader, frame_t *frame, fields_t *outer)
{
    tree_node_t *node = tree_node(frame->node);
    const fields_t *fields = &frame->fields;
    if (!finish_type_text(reader, node, fields)) {
        return false;
    }
    if (tree_text_is(fields->kind, "AlignedAttr")) {
        tree_node(node->parent)->flags |= TREE_ALIGNED;
        node->flags |= TREE_ALIGNED | (node->first == TREE_NONE ? TREE_BY_TYPE : 0U);
    }
    if (tree_text_is(fields->kind, "C11NoReturnAttr") || tree_text_is(fields->kind, "NoReturnAttr")) {
        tree_node(node->parent)->flags |= TREE_ENDS;
    }
    node->offset = fields->begin;
    node->end = fields->end;
    node->flags |= fields->has_begin ? 0U : TREE_NOWHERE;
    if (tree_text_is(fields->kind, "PureAttr") || tree_text_is(fields->kind, "ConstAttr")) {
        tree_node(node->parent)->flags |= TREE_PURE;
    }
    if (node->kind == TREE_BLOCK) {
        tree_node(node->parent)->flags |= TREE_BODY;
    }
    if (fields->type.length > 0U) {
        node->type = (uint8_t)tree_type_class(fields->type);
        node->flags |= tree_type_flags(fields->type);
        bool constant = tree_text_is(fields->kind, "EnumConstantDecl");
        node->flags |= constant && node->type != TYPE_INT ? TREE_NOT_INT : 0U;
    }
    if (tree_text_is(fields->kind, "TypedefDecl")) {
        if (!finish_alias(reader, fields)) {
            return false;
        }
    } else {
        outer->anonymous_enum = outer->anonymous_enum || fields->anonymous_enum;
        outer->anonymous_record = outer->anonymous_record || fields->anonymous_record;
        outer->owned_tag = fields->owned_tag != 0U ? fields->owned_tag : outer->owned_tag;
    }
    if (node->kind == TREE_IGNORED || fields->name.length == 0U) {
        return true;
    }
    node->name = tree_add_name(fields->name.text, fields->name.length);
    return node->name != TREE_NONE || fail(reader, "the syntax tree has too many names");
}

static bool read_node(reader_t *reader, uint32_t parent, uint32_t *last, uint32_t depth, fields_t *outer)
{
    if (depth > (uint32_t)TREE_DEPTH_MAX) {
        return fail(reader, "the syntax tree is nested too deeply");
    }
    if (!take(reader, '{')) {
        return fail(reader, "the syntax tree is damaged");
    }
    frame_t frame;
    memset(&frame, 0, sizeof frame);
    frame.depth = depth;
    frame.last = TREE_NONE;
    frame.fields.kind.text = "";
    frame.node = tree_add_node(parent, last);
    if (frame.node == TREE_NONE) {
        return fail(reader, "the syntax tree is too large");
    }
    bool started = false;
    tree_text_t key;
    while (next_key(reader, &started, &key)) {
        if (!read_field(reader, key, &frame)) {
            return false;
        }
    }
    return reader->error == NULL && finish_node(reader, &frame, outer);
}

bool tree_json_read(const char *text, size_t length, uint32_t *first, const char **error)
{
    memset(g_ids, 0, sizeof g_ids);
    g_id_count = 0U;
    tree_types_reset();
    reader_t reader = {text, length, 0U, NULL};
    fields_t outer;
    memset(&outer, 0, sizeof outer);
    uint32_t last = TREE_NONE;
    *first = tree_node_count();
    bool valid = read_node(&reader, TREE_NONE, &last, 0U, &outer);
    skip_space(&reader);
    if (!valid || reader.pos != length) {
        *error = reader.error != NULL ? reader.error : "the syntax tree is damaged";
        return false;
    }
    return true;
}

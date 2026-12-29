#ifndef RIGOR_SCAN_C_TYPES_H
#define RIGOR_SCAN_C_TYPES_H

#include "ast_node.h"
#include "type_tokens.h"

enum type_shape { SHAPE_UNREAD, SHAPE_UNKNOWN, SHAPE_PLAIN, SHAPE_FUNCTION, SHAPE_RECORD, SHAPE_UNNAMED_RECORD };

struct type_facts {
    struct type_tokens tokens;
    enum type_shape shape;
    unsigned shape_name;
    bool has_function;
    bool has_function_pointer;
    unsigned function;
    unsigned function_pointer;
};

struct type_set {
    bool known;
    unsigned *items;
    size_t count;
};

enum data_proof { DATA_UNREAD = 0, DATA_HOLDS_FUNCTION, DATA_PROVED };

struct data_reading {
    enum data_proof proof;
    struct list functions;
};

struct type_member {
    unsigned type;
    bool is_record;
    struct list types;
};

struct c_types {
    struct work work;
    struct names *names;
    struct type_vocabulary vocabulary;
    struct id_map typedefs;
    struct id_map record_index;
    struct id_map unnamed_index;
    struct list records;
    struct id_map variable_index;
    struct list variables;
    struct id_map fact_index;
    struct list facts;
    struct id_map behind_index;
    struct list behind;
    struct id_map plain_index;
};

void c_types_open(struct c_types *types, struct unit_files *files, struct node *root);
const struct type_facts *c_type_shape(struct c_types *types, unsigned name);
struct type_tokens c_type_tokens(struct c_types *types, struct text type);
struct json_value *c_type_function(struct c_types *types, struct text type, bool pointer);
struct type_set c_type_functions(struct c_types *types, struct text type);
struct data_reading c_type_read_data(struct c_types *types, const struct list *written);
const struct data_reading *c_type_read_behind(struct c_types *types, unsigned type);
enum data_proof c_type_read_array_pointer(struct c_types *types, struct text type);
struct type_tokens c_type_element(struct c_types *types, struct type_tokens tokens, bool *array);
struct type_tokens c_type_written_tokens(struct c_types *types, struct text type);
bool c_type_is_unnamed_record(struct c_types *types, struct text type);
void c_type_add_all(struct c_types *types, struct list *into, const struct list *added);
bool c_type_add_members(struct c_types *types, unsigned record, struct list *members);
struct list c_type_members(struct c_types *types, const struct node *record);
struct type_set c_type_member_functions(struct c_types *types, const struct type_member *member);
struct type_set type_set_of(struct c_types *types, const struct list *found);
struct type_set type_set_join(struct c_types *types, const struct type_set *left, const struct type_set *right);
bool type_tokens_equal(const struct type_tokens *left, const struct type_tokens *right);
bool c_type_is_same(struct c_types *types, const struct type_tokens *left, const struct type_tokens *right);
bool c_type_holds_record(struct c_types *types, struct text type, struct text record);
void c_type_note_variable(struct c_types *types, const struct node *node);
struct list c_type_typeof_types(struct c_types *types, unsigned type);
struct list c_type_typedef_types(struct c_types *types, unsigned type);
struct list c_type_record_types(struct c_types *types, struct text type);
struct text c_type_unnamed_place(struct text type);
struct text c_type_node_place(struct arena *arena, const struct node *node);

#endif

/* The syntax tree of preprocessed C as the pinned clang reads it (`-ast-dump=json`), kept small: only what the agreement checks need.
 * All files of one run stand in one pool, so a check can follow a call from one file into another. */
#ifndef PROMISE_TREE_H
#define PROMISE_TREE_H

#include "cbmc.h"
#include "limits.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TREE_NONE UINT32_MAX

typedef enum {
    TREE_IGNORED = 0,
    TREE_FUNCTION,
    TREE_PARAMETER,
    TREE_VARIABLE,
    TREE_FIELD,
    TREE_RECORD,
    TREE_TYPE_NAME,
    TREE_STATEMENT,
    TREE_BLOCK,
    TREE_RETURN,
    TREE_BINARY,
    TREE_COMPOUND_ASSIGN,
    TREE_UNARY,
    TREE_CONDITIONAL,
    TREE_CALL,
    TREE_MEMBER,
    TREE_SUBSCRIPT,
    TREE_NAME,
    TREE_CAST,
    TREE_PAREN,
    TREE_COMPOUND_LITERAL,
    TREE_INIT_LIST,
    TREE_LITERAL,
    TREE_UNKNOWN
} tree_kind_t;

typedef enum {
    TYPE_UNKNOWN = 0,
    TYPE_VOID,
    TYPE_SMALL,
    TYPE_INT,
    TYPE_UNSIGNED,
    TYPE_WIDE,
    TYPE_FLOATING,
    TYPE_ENUM,
    TYPE_RECORD,
    TYPE_POINTER,
    TYPE_ARRAY,
    TYPE_FUNCTION
} tree_type_t;

typedef enum {
    OP_NONE = 0,
    OP_ASSIGN,
    OP_COMMA,
    OP_LOGICAL,
    OP_EQUALITY,
    OP_ORDERING,
    OP_SHIFT,
    OP_ARITHMETIC,
    OP_ADDRESS,
    OP_DEREFERENCE,
    OP_NOT,
    OP_STEP
} tree_op_t;

typedef enum {
    CAST_NONE = 0,
    CAST_READ,
    CAST_DECAY,
    CAST_INTEGRAL,
    CAST_FROM_INTEGER,
    CAST_NULL,
    CAST_TO_INTEGER,
    CAST_FLOATING,
    CAST_OTHER
} tree_cast_t;

enum {
    TREE_ARROW = 1U,
    TREE_STATIC = 2U,
    TREE_EXTERN = 4U,
    TREE_CONST = 8U,
    TREE_POINTEE_CONST = 16U,
    TREE_UNION = 32U,
    TREE_IMPLICIT = 64U,
    TREE_USER = 128U,
    TREE_BODY = 256U,
    TREE_FILE_SCOPE = 512U,
    TREE_PURE = 1024U,
    TREE_NOWHERE = 2048U,
    TREE_NOT_INT = 4096U,
    TREE_TYPEDEF = 8192U,
    TREE_ALIGNED = 16384U,
    TREE_FIXED = 32768U,
    TREE_STRING = 65536U,
    TREE_UNEQUAL = 131072U,
    TREE_ENDS = 262144U,
    TREE_JUMP = 524288U,
    TREE_LOOP = 1048576U,
    TREE_BITS = 2097152U,
    TREE_BY_TYPE = 4194304U,
    TREE_MADE = 8388608U
};

/* `word` is the kind as clang names it, `act` its operator, its conversion, the type that `sizeof` asks for, the value of a constant or the label of a jump, and `odd` something that clang
 * says about the node and that the reader does not know.
 * `offset` and `end` are places in the text of the unit. `text` is the type as clang writes it, without its outermost typedef.
 * `name` of a literal is its value. `sign`: the first sign of an operator. TREE_ENDS: declared `_Noreturn`.
 * TREE_JUMP: a `goto`. TREE_BITS: a bit-field. TREE_BY_TYPE: an alignment that is the name of a type. TREE_LOOP: `for`, `while` and `do`, with the sign 'f', 'w' or 'd'. TREE_MADE: the compiler declared it itself. TREE_FIXED: the compiler needs the value itself, so no function may be called there. */
typedef struct {
    uint8_t kind;
    uint8_t type;
    uint8_t op;
    uint8_t cast;
    char sign;
    uint32_t flags;
    uint32_t name;
    uint32_t ref;
    uint32_t parent;
    uint32_t first;
    uint32_t next;
    uint32_t offset;
    uint32_t end;
    uint32_t text;
    uint32_t word;
    uint32_t act;
    uint32_t odd;
} tree_node_t;

typedef struct {
    const char *path;
    const char *shown_path;
    uint32_t first;
} tree_unit_t;

typedef struct {
    const char *path;
    const char *shown_path;
} tree_input_t;

void tree_reset(void);

/* Reads one preprocessed file with the compiler and adds it as the next unit. */
bool tree_load(const promise_opts_t *opts, const tree_input_t *input, const char **error);

uint32_t tree_unit_count(void);

const tree_unit_t *tree_unit(uint32_t index);

uint32_t tree_unit_of(uint32_t node);

/* The first node after a unit. */
uint32_t tree_unit_end(uint32_t unit);

tree_node_t *tree_node(uint32_t index);

uint32_t tree_node_count(void);

const char *tree_name(uint32_t name);

uint32_t tree_name_find(const char *text);

uint32_t tree_name_find_part(const char *text, size_t length);

/* The node stands in the text of a product, at the top of its file or inside one of its functions. */
bool tree_in_product(uint32_t node);

/* A text for the compiler. `read`: it could read the text, and its answer stands in promise_stdout_buf() with `answered` bytes. */
typedef struct {
    const char *text;
    size_t length;
    bool read;
    size_t answered;
} tree_question_t;

/* Lets the compiler read a text with questions (compiler_numbers.h). False: it did not run to its end. */
bool tree_read_again(const promise_opts_t *opts, tree_question_t *question, const char **error);

/* The text of a unit, valid until the next call of tree_load, tree_place or tree_text. */
bool tree_text(uint32_t unit, const char **text, size_t *length);

/* The file and the line, as people know them, of a place in the text of a unit. */
bool tree_place(uint32_t unit, uint32_t offset, char *file, size_t cap, uint32_t *line);

#endif

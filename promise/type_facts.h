/* What the bytes of a C type may hold, from the way clang writes the type (docs/promise.md, "One text, one program"). */
#ifndef PROMISE_TYPE_FACTS_H
#define PROMISE_TYPE_FACTS_H

#include "tree.h"

#include <stdbool.h>
#include <stdint.h>

/* `key` is the same for two spellings of one type. `address`: a pointer is somewhere in it. `truth`: a bool is somewhere in it.
 * `strict`: it must stand at a stricter address than its parts need. `gaps`: bytes between the members that no value has, which the
 * compiler may drop when it copies. `constant`: const itself. `frozen`: a const member is somewhere in it.
 * `uneven`: a union that its largest member does not fill, or whose size could not be followed. `unclear`: the type could not be followed. */
typedef struct {
    uint64_t key;
    bool nothing;
    bool function;
    bool address;
    bool truth;
    bool strict;
    bool gaps;
    bool constant;
    bool frozen;
    bool uneven;
    bool unclear;
    uint32_t align;
    uint64_t size;
} type_facts_t;

/* Finds the typedefs and the records of all units. */
bool type_facts_collect(const char **error);

/* The facts of what a pointer points to. */
type_facts_t type_facts_pointee(uint32_t unit, uint32_t type_text);

type_facts_t type_facts_of(uint32_t unit, uint32_t type_text);

/* The facts of a variable or a compound literal; the type may be a struct without a name right before it. */
type_facts_t type_facts_object(uint32_t node);

/* The union or struct at a node; the key is never 0. */
type_facts_t type_facts_record(uint32_t unit, uint32_t record);

/* Some byte of the type means something else to the prover than to the compiler. */
bool type_facts_open(const type_facts_t *facts);

/* The same bytes read as two such types have no meaning that the prover and the compiler share. */
bool type_facts_clash(const type_facts_t *left, const type_facts_t *right);

/* What a type leads to, past every typedef, bracket and star. `word` is a plain type, or a tag with its name. `pointed`: a star stood before it.
 * `function`: it is a function. `choice`: it is an enum. `endless`: an array without a known size. `record`: its struct or union, TREE_NONE when it is unknown. */
typedef struct {
    const char *word;
    bool pointed;
    bool function;
    bool choice;
    bool endless;
    uint32_t record;
} type_root_t;

/* `word` is valid until the next call. False: the type could not be followed. */
bool type_facts_root(uint32_t unit, uint32_t type_text, type_root_t *root);

/* `char **` seen as `const char *const *`: nothing but a promise not to write. */
bool type_facts_only_adds_const(uint32_t from_text, uint32_t to_text);

#endif

/* What an expression may read and what it may change (docs/promise.md, "One text, one program").
 * It answers one question: may one part of an expression change what another part reads or changes? When it does not know, it says yes. */
#ifndef PROMISE_EFFECTS_H
#define PROMISE_EFFECTS_H

#include "tree.h"

#include <stdbool.h>
#include <stdint.h>

enum { EFFECT_MAX = 24, PARAMETERS_MAX = 32 };

/* OBJECT_EVERY: the list was too long or a part is not known. OBJECT_ANY: reached by a pointer of unknown origin.
 * OBJECT_WORLD: what a function without a body here may touch. OBJECT_LIBRARY: hidden state of the C library. */
enum { OBJECT_EVERY = 0, OBJECT_ANY = 1, OBJECT_WORLD = 2, OBJECT_LIBRARY = 3, OBJECT_PARAMETER = 4, OBJECT_VARIABLE = 64 };

/* `via` is the variable whose first member `member` is meant: two different members of one variable share no bytes. */
typedef struct {
    uint32_t object;
    uint32_t via;
    uint32_t member;
    bool called;
} effect_item_t;

typedef struct {
    effect_item_t items[EFFECT_MAX];
    uint32_t count;
} effect_set_t;

typedef struct {
    effect_set_t reads;
    effect_set_t writes;
} effects_t;

effect_item_t effect_plain(uint32_t object);

void effect_add(effect_set_t *set, effect_item_t item);

void effect_join(effect_set_t *set, const effect_set_t *more);

/* `direct_only`: leave out of `right` what happens inside a called function. */
bool effect_sets_meet(const effect_set_t *left, const effect_set_t *right, bool direct_only);

bool effects_conflict(const effects_t *left, const effects_t *right);

#endif

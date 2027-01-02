/* How long an object lives and what it holds when the promised function begins (docs/promise.md, "One text, one program"). */
#ifndef PROMISE_LIFETIMES_H
#define PROMISE_LIFETIMES_H

#include <stdbool.h>
#include <stdint.h>

/* A `goto` stands between the two nodes. */
bool lifetimes_jump(uint32_t first, uint32_t end);

/* A compound literal whose place is kept, and that the program may reach twice while the object lives: in the head of a loop, or anywhere
 * in a function with a `goto`. The compiler has one object there, the prover a new one each time. */
bool lifetimes_literal(uint32_t node, bool jumps);

/* A compound literal outside of every function that may change: the prover keeps it at its first value. */
bool lifetimes_lasting_literal(uint32_t node);

/* The object that the expression at `node` names lasts for the whole program, may change, and has a const member: the prover keeps all its
 * members at their first values. TREE_NONE for every other expression. */
uint32_t lifetimes_frozen(uint32_t node);

#endif

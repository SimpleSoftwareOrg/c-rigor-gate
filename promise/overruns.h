/* A pointer to a member must not walk on to the next member (docs/promise.md, "One text, one program").
 * The prover checks the bounds of a whole object, not of a member. So a struct that holds a pointer, a bool or a gap may not hand out the
 * address of a member as a pointer when the program also moves pointers of that type. */
#ifndef PROMISE_OVERRUNS_H
#define PROMISE_OVERRUNS_H

#include "type_facts.h"
#include "views.h"

void overruns_reset(void);

/* Two types whose pointers become one another. */
void overruns_join(uint64_t left, uint64_t right);

/* The pointer expression at `node` names a member itself, `&pair.first` or `pair.cells`: the node of that member, or TREE_NONE. */
uint32_t overruns_member(uint32_t node);

/* The address of a member goes on as a pointer. */
void overruns_hand_out(uint32_t node, uint32_t member);

/* A pointer to such a type moves, or a library function walks along it. */
void overruns_move(uint64_t key);

/* After the last function. */
bool overruns_finish(views_report_t report, const char **error);

#endif

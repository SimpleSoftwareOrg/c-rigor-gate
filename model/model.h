/* The interface of a `c_model` target (docs/model.md). The product implements these functions in the `srcs` of the `c_model`
 * target; the gate owns `main`, the search over the states, the limits and the result.
 *
 * Rules for a model:
 *  - A state is `model_state_bytes()` bytes and nothing else. Two states are the same state only when all their bytes are equal,
 *    so a state is written field by field (or copied from a struct without padding), and unused fields are always written alike.
 *  - Every function is deterministic in its arguments. The model keeps nothing between two calls: no static variable that a
 *    call changes, no clock, no random number, no file, no thread, no process.
 *  - The state passed in is a copy, aligned for any type. Read a struct out of it and write it back with memcpy.
 *  - `model_step` calls the real step function of the module under test. The invariant is the model's own statement.
 */
#ifndef MODEL_MODEL_H
#define MODEL_MODEL_H

#include <stdbool.h>
#include <stdint.h>

#define MODEL_STATE_BYTES_MAX 256U
#define MODEL_ACTIONS_MAX 32U
#define MODEL_NAME_MAX 48U /* with the final 0 */

/* The bytes of one state: 1 to MODEL_STATE_BYTES_MAX. */
uint32_t model_state_bytes(void);
/* The kinds of action: 1 to MODEL_ACTIONS_MAX. An action is a number below it. */
uint32_t model_action_count(void);
/* The name of an action: lowercase letters, digits, `_` and `-`, and no two alike. */
const char *model_action_name(uint32_t action);
/* Write the first state. The bytes arrive as zeros. */
void model_initial(uint8_t *state);
/* Can this action happen in this state? */
bool model_enabled(const uint8_t *state, uint32_t action);
/* Change the state as the action does. Called only for an action that is enabled in it. */
void model_step(uint8_t *state, uint32_t action);
/* What must hold in every reachable state. */
bool model_invariant(const uint8_t *state);
/* May the protocol rest here for good? A state without an enabled action that is not final is a deadlock. */
bool model_is_final(const uint8_t *state);

#endif

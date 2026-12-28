#include "model/model.h"

#include <string.h>

#include "lock.h"

enum { LOOK_A = 0, LOOK_B, TAKE_A, TAKE_B, LEAVE_A, LEAVE_B, ACTIONS };

static lock_state_t lock_of(const uint8_t *state) {
    lock_state_t lock;
    memcpy(&lock, state, sizeof lock);
    return lock;
}

uint32_t model_state_bytes(void) {
    return (uint32_t)sizeof(lock_state_t);
}

uint32_t model_action_count(void) {
    return ACTIONS;
}

const char *model_action_name(uint32_t action) {
    static const char *const names[ACTIONS] = {"look-a", "look-b", "take-a", "take-b", "leave-a", "leave-b"};
    return names[action];
}

void model_initial(uint8_t *state) {
    const lock_state_t lock = {LOCK_FREE, {PARTY_AWAY, PARTY_AWAY}};
    memcpy(state, &lock, sizeof lock);
}

bool model_enabled(const uint8_t *state, uint32_t action) {
    static const uint8_t from[ACTIONS] = {PARTY_AWAY, PARTY_AWAY, PARTY_SAW_FREE, PARTY_SAW_FREE, PARTY_INSIDE, PARTY_INSIDE};
    return lock_of(state).party[action % 2U] == from[action];
}

void model_step(uint8_t *state, uint32_t action) {
    lock_state_t lock = lock_of(state);
    uint8_t party = (uint8_t)(action % 2U);
    if (action < TAKE_A) {
        lock = lock_look(lock, party);
    } else {
        lock = action < LEAVE_A ? lock_take(lock, party) : lock_leave(lock, party);
    }
    memcpy(state, &lock, sizeof lock);
}

bool model_invariant(const uint8_t *state) {
    lock_state_t lock = lock_of(state);
    return lock.party[0] != PARTY_INSIDE || lock.party[1] != PARTY_INSIDE;
}

bool model_is_final(const uint8_t *state) {
    (void)state;
    return false;
}

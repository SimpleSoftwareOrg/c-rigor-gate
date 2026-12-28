#include "lock.h"

lock_state_t lock_look(lock_state_t lock, uint8_t party) {
    lock.party[party] = lock.owner == LOCK_FREE ? PARTY_SAW_FREE : PARTY_AWAY;
    return lock;
}

lock_state_t lock_take(lock_state_t lock, uint8_t party) {
    if (lock.owner != LOCK_FREE) {
        lock.party[party] = PARTY_AWAY;
        return lock;
    }
    lock.owner = (uint8_t)(party + 1U);
    lock.party[party] = PARTY_INSIDE;
    return lock;
}

lock_state_t lock_leave(lock_state_t lock, uint8_t party) {
    lock.owner = LOCK_FREE;
    lock.party[party] = PARTY_AWAY;
    return lock;
}

#ifndef LOCK_H
#define LOCK_H

#include <stdint.h>

/* A lock for two parties. A party first looks whether the lock is free and takes it in a second step, so the other one can
 * come between the two. */
enum { LOCK_FREE = 0 };
typedef enum { PARTY_AWAY = 0, PARTY_SAW_FREE, PARTY_INSIDE } party_t;

typedef struct {
    uint8_t owner; /* LOCK_FREE, or the party's number plus 1 */
    uint8_t party[2];
} lock_state_t;

lock_state_t lock_look(lock_state_t lock, uint8_t party);
lock_state_t lock_take(lock_state_t lock, uint8_t party);
lock_state_t lock_leave(lock_state_t lock, uint8_t party);

#endif

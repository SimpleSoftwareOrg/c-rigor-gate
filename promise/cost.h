/* Optional user-space instruction count of the CBMC processes of one runner call (--cost). */
#ifndef PROMISE_COST_H
#define PROMISE_COST_H

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

void promise_cost_begin(const char *path);
bool promise_cost_enabled(void);
int promise_cost_open(pid_t pid);
void promise_cost_read(int fd);
void promise_cost_fail(void);
bool promise_cost_write(void);

#endif

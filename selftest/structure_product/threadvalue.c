/* The same port, but the thread runs what the caller gave: that may be any function whose address is taken, start itself too. */
#include <pthread.h>
#include <stddef.h>

static int start(void *(*runs)(void *), void *arg)
{
    static pthread_t thread;
    return pthread_create(&thread, NULL, runs, arg);
}

struct start_ops {
    int (*start)(void *(*runs)(void *), void *arg);
};

const struct start_ops start_table = { start };

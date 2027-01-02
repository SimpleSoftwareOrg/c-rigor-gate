/* The function that the thread runs comes back to start through two calls through the ops table, one after the other. */
#include <pthread.h>
#include <stddef.h>

struct ring_ops {
    int (*start)(void *);
    int (*next)(long);
};

extern const struct ring_ops ring_table;

static void *runs(void *arg)
{
    return ring_table.next(1) == 0 ? arg : NULL;
}

static int start(void *arg)
{
    static pthread_t thread;
    return pthread_create(&thread, NULL, runs, arg);
}

static int next(long count)
{
    return count > 0 ? ring_table.start(NULL) : 1;
}

const struct ring_ops ring_table = { start, next };

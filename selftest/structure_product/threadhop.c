/* The function that the thread runs comes back to start through the ops table. */
#include <pthread.h>
#include <stddef.h>

struct start_ops {
    int (*start)(void *);
};

extern const struct start_ops start_table;

static void *runs(void *arg)
{
    return start_table.start(arg) == 0 ? arg : NULL;
}

static int start(void *arg)
{
    static pthread_t thread;
    return pthread_create(&thread, NULL, runs, arg);
}

const struct start_ops start_table = { start };

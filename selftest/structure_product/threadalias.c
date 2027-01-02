/* A thread gets a pointer whose type is the name of a function type: a value like any other. */
#include <pthread.h>
#include <stddef.h>

typedef void *run_fn(void *);

static int start(run_fn *runs, void *arg)
{
    static pthread_t thread;
    return pthread_create(&thread, NULL, runs, arg);
}

struct start_ops {
    int (*start)(run_fn *runs, void *arg);
};

const struct start_ops start_table = { start };

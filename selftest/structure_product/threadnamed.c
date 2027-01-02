/* A port whose start function is in an ops table and names the function that the thread runs: the system can call that one and no other. */
#include <pthread.h>
#include <stddef.h>

static void *runs(void *arg)
{
    return arg;
}

static int start(void *arg)
{
    static pthread_t thread;
    return pthread_create(&thread, NULL, runs, arg);
}

struct start_ops {
    int (*start)(void *);
};

const struct start_ops start_table = { start };

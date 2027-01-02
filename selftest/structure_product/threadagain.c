/* The function that the thread runs starts the next thread. */
#include <pthread.h>
#include <stddef.h>

static int start(void *arg);

static void *runs(void *arg)
{
    return start(arg) == 0 ? arg : NULL;
}

static int start(void *arg)
{
    pthread_t thread;
    return pthread_create(&thread, NULL, runs, arg);
}

int first(void *arg)
{
    return start(arg);
}

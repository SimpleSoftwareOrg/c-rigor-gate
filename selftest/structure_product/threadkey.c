/* A thread that ends calls back the function of its key. That function goes to pthread_key_create out of a table, so no call outside of the product names
 * it, and it comes back to the function that starts the thread. */
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>

struct ends {
    bool (*start)(void *arg);
    void (*ended)(void *arg);
    bool (*ready)(void);
};

extern const struct ends ends_table;
static pthread_key_t key;

static void ended(void *arg)
{
    if (!ends_table.start(arg)) {
        return;
    }
}

static bool ready(void)
{
    return pthread_key_create(&key, ends_table.ended) == 0;
}

static void *runs(void *arg)
{
    return pthread_setspecific(key, arg) == 0 ? arg : NULL;
}

static bool start(void *arg)
{
    static pthread_t thread;
    return pthread_create(&thread, NULL, runs, arg) == 0;
}

const struct ends ends_table = {start, ended, ready};

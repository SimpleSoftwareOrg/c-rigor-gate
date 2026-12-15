#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void *volatile g_kept;

static void *leak_in_thread(void *unused) {
    g_kept = calloc(1, 152);
    g_kept = NULL;
    return unused;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    (void)data;
    pthread_t thread;
    if (size == 2 && pthread_create(&thread, NULL, leak_in_thread, NULL) == 0) {
        pthread_join(thread, NULL);
    }
    return 0;
}

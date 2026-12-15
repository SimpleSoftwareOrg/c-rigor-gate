#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void *volatile g_kept;

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    (void)data;
    if (size == 2) {
        g_kept = malloc(184);
        g_kept = NULL;
    }
    return 0;
}

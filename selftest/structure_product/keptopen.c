/* #857: nothing says what a callee outside the product does with the address, so it is told, not passed over. */
#include <stdint.h>
#include <stdlib.h>

int32_t kept_open(const char *text);
int32_t kept_open(const char *text)
{
    char *end = 0;
    long value = strtol(text, &end, 0);
    return end == text || value != 1 ? 0 : 1;
}

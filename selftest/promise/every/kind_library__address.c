#include <stdint.h>
#include <string.h>
extern uint32_t f(uint32_t value);
uint32_t caller(const char *text) { int (*compare)(const char *, const char *) = strcmp; return f(compare(text, text) == 0 ? 5U : 500U); }
uint32_t good(uint32_t value) { return f(value % 100U); }

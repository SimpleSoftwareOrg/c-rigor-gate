#include <stdint.h>
#include <stdlib.h>
uint32_t module_value(uint32_t v) { uint32_t *p = malloc(sizeof *p); *p = v + 33U; uint32_t r = *p; free(p); return r; }

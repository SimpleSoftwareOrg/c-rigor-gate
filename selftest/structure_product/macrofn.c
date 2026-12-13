#include <stdint.h>
#define DEFINE_GETTER(name, value) int32_t name(void) { return value; }

static const int32_t macrofn_value = 7;

DEFINE_GETTER(macrofn, macrofn_value)

#include "selftest/promise/every/inline_held.h"
uint32_t caller(void) { return f(held()); }
uint32_t good(void) { return f(plain()); }

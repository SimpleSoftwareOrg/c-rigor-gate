#include <stdint.h>
#include "rt/require.h"
extern uint32_t f(uint32_t value);
struct point { int x; int y; };
union box { int i; long l; };
enum color { RED, GREEN };
struct point struct_named_bad(void) { (void)f(200U); struct point p = {0, 0}; return p; }
struct point struct_named_good(uint32_t value) { rigor_require(value <= 100U); (void)f(value); struct point p = {0, 0}; return p; }
struct { int x; } struct_anon_bad(void) { (void)f(200U); }
struct { int x; } struct_anon_good(uint32_t value) { rigor_require(value <= 100U); (void)f(value); }
union box union_named_bad(void) { (void)f(200U); union box b = {0}; return b; }
union box union_named_good(uint32_t value) { rigor_require(value <= 100U); (void)f(value); union box b = {0}; return b; }
enum color enum_named_bad(void) { (void)f(200U); return RED; }
enum color enum_named_good(uint32_t value) { rigor_require(value <= 100U); (void)f(value); return GREEN; }
uint32_t *pointer_bad(void) { (void)f(200U); return 0; }
uint32_t *pointer_good(uint32_t value) { rigor_require(value <= 100U); (void)f(value); return 0; }
const uint32_t *const_order_bad(void) { (void)f(200U); return 0; }
uint32_t const *const_order_good(uint32_t value) { rigor_require(value <= 100U); (void)f(value); return 0; }

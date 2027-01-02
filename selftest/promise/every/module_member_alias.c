#include <stdint.h>
extern uint32_t f(uint32_t value);
struct entry { const char *alias; uint32_t step, weak; };
static uint32_t length(const struct entry *entry) { return entry->alias[0] == 'a' ? 1U : 2U; }
uint32_t good(void) { struct entry entry = {.alias = "a", .step = 5U, .weak = 0U}; return f(entry.step + entry.weak + length(&entry)); }

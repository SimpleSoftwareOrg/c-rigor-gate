#include <stdint.h>
#include <stdbool.h>
extern uint32_t f(uint32_t value);
union cell { uint8_t byte; bool set; };
static void enter(union cell *cell) { cell->byte = 2U; }
static uint32_t leave(const union cell *cell) { return (uint32_t)cell->set; }
uint32_t caller(void) { union cell cell; cell.byte = 2U; return f((uint32_t)cell.set); }
uint32_t caller_apart(void) { union cell cell; enter(&cell); return f(leave(&cell)); }
uint32_t good(uint32_t value) { return f(value % 100U); }

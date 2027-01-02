#include <assert.h>
#include <stdint.h>
static inline const char *checked_name(uint32_t v) {
    assert(v > 2U);
    return __func__;
}
static inline const char *time_of_log(void) {
    return "12:30:07";
}
uint32_t module_value(uint32_t v) {
    const uint32_t first = __COUNTER__;
    const uint32_t lines = __LINE__ - 12U;
    const uint32_t file = __FILE_NAME__[0] == 'g' ? 10U : 0U;
    const uint32_t tool = __clang_major__ > 1 && __VERSION__[0] != 'x' ? 20U : 0U;
    return v + (__COUNTER__ - first) + lines + file + tool + ("12:30"[1] == '2' ? 2U : 0U);
}

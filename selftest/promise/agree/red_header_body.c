#define __USE_EXTERN_INLINES 1
#include <stdint.h>
#include <sys/sysmacros.h>
uint32_t module_value(uint32_t v) {
    return v + 33U + gnu_dev_major(v);
}

#include "rt/require.h"
#include "rt/platform.h"
#include "table.h"

static const int32_t table_second_value = 20;

int main(void) {
    int32_t value = table_get(1);
    rigor_require(value == table_second_value);
    return 0;
}

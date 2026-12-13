#include <stdint.h>
static const int32_t gotos_two = 2;
static const int32_t gotos_three = 3;
static const int32_t gotos_four = 4;
static const int32_t gotos_five = 5;
int32_t gotos(int32_t v)
{
    if (v == 1) goto done;
    if (v == gotos_two) goto done;
    if (v == gotos_three) goto done;
    if (v == gotos_four) goto done;
    if (v == gotos_five) goto done;
    v += 1;
done:
    return v;
}

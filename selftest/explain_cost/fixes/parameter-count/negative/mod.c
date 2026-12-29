#include <stdint.h>

struct five {
    int32_t a;
    int32_t b;
    int32_t c;
    int32_t d;
    int32_t e;
};

static int32_t combine_five(const struct five *v)
{
    return v->a + v->b + v->c + v->d + v->e;
}

int32_t mod_combine(int32_t x)
{
    struct five v = {x, x, x, x, x};
    return combine_five(&v);
}
#pragma GCC diagnostic ignored "-Wunused"

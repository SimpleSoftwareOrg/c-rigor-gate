#include <stdint.h>
/* Green: every rule at its limit, none over. */
static const int32_t decision_two = 2;
static const int32_t decision_three = 3;
static const int32_t decision_four = 4;
static const int32_t decision_five = 5;
static const int32_t decision_six = 6;
static const int32_t decision_seven = 7;
static const int32_t decision_eight = 8;
static const int32_t decision_nine = 9;
static const int32_t twice_factor = 2;
int32_t exact20_entry(int32_t v);
int32_t use_apply(int32_t v);
int32_t exact20(int32_t v)
{
    v += 1;
    v += 1;
    v += 1;
    v += 1;
    v += 1;
    v += 1;
    v += 1;
    v += 1;
    v += 1;
    v += 1;
    v += 1;
    v += 1;
    v += 1;
    v += 1;
    v += 1;
    v += 1;
    v += 1;
    return v;
}

int32_t four_params(int32_t a, int32_t b, int32_t c, int32_t d)
{
    return a + b + c + d;
}

int32_t nest3(int32_t a, int32_t b, int32_t c)
{
    int r = 0;
    if (a) {
        if (b) {
            if (c) {
                r = 1;
            }
        }
    }
    return r;
}

int32_t decisions10(int32_t v)
{
    int r = 0;
    if (v == 1) { r = 1; }
    if (v == decision_two) { r = decision_two; }
    if (v == decision_three) { r = decision_three; }
    if (v == decision_four) { r = decision_four; }
    if (v == decision_five) { r = decision_five; }
    if (v == decision_six) { r = decision_six; }
    if (v == decision_seven) { r = decision_seven; }
    if (v == decision_eight) { r = decision_eight; }
    if (v == decision_nine) { r = decision_nine; }
    return r;
}

int32_t statements20(int32_t v)
{
    v+=1;v+=1;v+=1;v+=1;v+=1;v+=1;v+=1;v+=1;v+=1;v+=1;
    v+=1;v+=1;v+=1;v+=1;v+=1;v+=1;v+=1;v+=1;v+=1;
    return v;
}

/* An indirect call, and the address of a function of this module: twice() cannot reach apply(). */
static int apply(int (*fn)(int), int v)
{
    return fn(v);
}

static int twice(int x)
{
    return x * twice_factor;
}

int32_t use_apply(int32_t v)
{
    return apply(twice, v);
}

int32_t exact20_entry(int32_t v)
{
    return exact20(v);
}

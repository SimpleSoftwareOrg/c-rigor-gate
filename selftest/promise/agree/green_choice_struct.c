#include <stdint.h>
struct row {
    uint8_t mark;
    uint32_t cells[3];
};
union word {
    uint32_t whole;
    int32_t number;
};
struct pair {
    union word word;
    uint8_t last;
};
struct pairs {
    struct pair left;
    struct pair right;
};
static struct row make(uint32_t value) {
    struct row row = {1U, {value, value + 1U, value + 2U}};
    return row;
}
static uint32_t sum(struct row row) {
    return row.mark + row.cells[0] + row.cells[1] + row.cells[2];
}
static struct row pick(const struct row *left, const struct row *right, uint32_t way) {
    return way == 0U ? *left : way == 1U ? *right : make(4U);
}
static uint32_t pairs(uint32_t v) {
    struct pairs both = {{{v}, 1U}, {{7U}, 2U}};
    both.left = v > 50U ? both.right : both.left;
    both.right = v > 50U ? both.right : both.left;
    return v > 50U ? (both.left.word.whole == 7U ? 0U : 200U) : (both.right.word.whole == v && both.right.last == 1U ? 0U : 200U);
}
uint32_t module_value(uint32_t v) {
    struct row left = {2U, {1U, 2U, 3U}};
    struct row right = make(2U);
    struct row third = v > 50U ? left : right;
    third = v > 60U ? third : right;
    third = (v > 70U) ? (third) : v > 30U ? left : third;
    uint32_t expected = v > 30U ? 8U : 10U;
    uint32_t seen = sum(third) == expected ? 0U : 200U;
    third = pick(&left, &right, v % 3U);
    seen += sum(v > 20U ? third : (struct row){1U, {0U, 0U, 0U}}) <= 16U ? 33U : 200U;
    return v + seen + pairs(v);
}

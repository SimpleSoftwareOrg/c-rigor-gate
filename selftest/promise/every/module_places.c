#include <stddef.h>
#include <stdint.h>
extern uint32_t f(uint32_t value);
typedef uint32_t (*step_t)(uint32_t value);
struct pair { uint32_t left; uint32_t right; };
struct three { uint32_t cells[3]; };
struct wide { uint8_t first; _Alignas(uint64_t) uint8_t second; };
struct table { uint32_t rows[2][2]; uint32_t rest[2]; };
static uint32_t five(uint32_t value) { return value % 2U + 5U; }
static const step_t g_steps[4] = {five, 0, five, five};
static const step_t g_full[2] = {five, five};
static const step_t g_promised[2] = {f, 0};
static void move(struct three *to, const struct three *from) { *to = *from; }
static ptrdiff_t between(const struct three *end, const struct three *begin) { return end - begin; }
static const uint32_t *right_of(const struct pair *pair) { return &pair->right; }
static uint32_t first(const uint32_t *row) { return row[0]; }
uint32_t good_entry(uint32_t value) {
    return f(g_steps[value % 4U] == 0 ? g_full[value % 2U](value) : g_steps[value % 4U](value));
}
uint32_t bad_entry(uint32_t value) {
    return f(g_steps[value % 4U](value));
}
uint32_t bad_promised_entry(uint32_t value) {
    return g_promised[value % 2U](5U);
}
uint32_t good_copy(void) {
    struct three both[2] = {{{5U, 6U, 7U}}, {{0U, 0U, 0U}}};
    move(&both[1], &both[0]);
    move(&both[1], &both[1]);
    return f(both[1].cells[2]);
}
uint32_t bad_copy(void) {
    uint32_t cells[4] = {5U, 6U, 7U, 8U};
    move((struct three *)&cells[1], (const struct three *)&cells[0]);
    return f(cells[3]);
}
uint32_t good_distance(void) {
    static const struct three cells[3] = {{{0U}}};
    return f((uint32_t)between(&cells[3], &cells[1]));
}
uint32_t bad_distance(void) {
    static const struct three left[2] = {{{0U}}};
    static const struct three right[2] = {{{0U}}};
    return f((uint32_t)(between(left, right) & 1) + 5U);
}
uint32_t odd_distance(void) {
    static const uint32_t cells[8] = {0U};
    return f((uint32_t)between((const struct three *)&cells[4], (const struct three *)&cells[0]));
}
uint32_t good_type(void) {
    return f((uint32_t)offsetof(struct wide, second));
}
uint32_t bad_type(void) {
    return f(offsetof(struct wide, second) == 1U ? 5U : 500U);
}
uint32_t good_member(void) {
    const struct pair pairs[2] = {{1U, 2U}, {3U, 4U}};
    return f(*right_of(&pairs[1]));
}
uint32_t bad_member(void) {
    const struct pair pairs[2] = {{1U, 2U}, {3U, 4U}};
    return f(right_of(pairs + 2) == 0 ? 500U : 5U);
}
uint32_t bad_row(void) {
    const struct table table = {{{1U, 2U}, {3U, 4U}}, {33U, 6U}};
    return f(first(table.rows[2]));
}

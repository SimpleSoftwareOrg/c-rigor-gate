/* ctest property tests: the draws of one case. See property.h and docs/ctest.md. */
#include "property_internal.h"

enum { EDGE = 15, BYTE_VALUES = 256 };

static uint64_t next_random(uint64_t *state) {
    uint64_t z;
    *state += 0x9E3779B97F4A7C15ULL;
    z = *state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

uint64_t ctest_draw_seed(uint64_t seed, uint64_t number) {
    uint64_t state = seed;
    uint64_t start = next_random(&state) ^ number;
    return next_random(&start);
}

static uint64_t fold(uint64_t value, uint64_t most) {
    return most == UINT64_MAX ? value : value % (most + 1);
}

/* A number in 0..most: one in eight from the lowest 16, one in eight from the highest 16, the rest from all of them. */
static uint64_t generate(ctest_draw_t *draw, uint64_t most) {
    uint64_t kind = next_random(&draw->random) % 8;
    uint64_t value = next_random(&draw->random);
    uint64_t edge = fold(value % (EDGE + 1), most);
    if (kind == 0) {
        return edge;
    }
    return kind == 1 ? most - edge : fold(value, most);
}

static uint64_t record(ctest_draw_t *draw, const ctest_range_t *range, uint64_t value) {
    ctest_draws_t *recorded = draw->recorded;
    if (recorded->count >= CTEST_DRAWS_MAX) {
        draw->fault = CTEST_DRAW_TOO_MANY;
        return 0;
    }
    draw->ranges[recorded->count] = *range;
    recorded->values[recorded->count] = value;
    recorded->count++;
    return value;
}

static uint64_t replayed(const ctest_draw_t *draw, uint64_t most) {
    size_t position = draw->recorded->count;
    return position < draw->replayed->count ? fold(draw->replayed->values[position], most) : 0;
}

/* `value`, or the constant this draw is to take when the range holds it. */
static uint64_t aimed(const ctest_draw_t *draw, const ctest_range_t *range, uint64_t value) {
    for (size_t i = 0; i < draw->target_count; i++) {
        if (draw->targets[i].position == draw->recorded->count && ctest_constant_fits(range, draw->targets[i].value, &value)) {
            break;
        }
    }
    return value;
}

static uint64_t draw_from(ctest_draw_t *draw, const ctest_range_t *range) {
    return record(draw, range, draw->replayed != NULL ? replayed(draw, range->most) : aimed(draw, range, generate(draw, range->most)));
}

uint64_t ctest_draw_below(ctest_draw_t *draw, uint64_t bound) {
    const ctest_range_t range = {0, bound - 1, 0};
    if (bound == 0) {
        draw->fault = CTEST_DRAW_EMPTY_RANGE;
        return 0;
    }
    return draw_from(draw, &range);
}

/* The draw counts from the number nearest to 0 upward, then, past the top of the range, downward. */
int64_t ctest_draw_between(ctest_draw_t *draw, int64_t low, int64_t high) {
    int64_t base = low > 0 ? low : (high < 0 ? high : 0);
    uint64_t above = (uint64_t)high - (uint64_t)base;
    const ctest_range_t range = {low, (uint64_t)high - (uint64_t)low, 0};
    uint64_t value;
    if (low > high) {
        draw->fault = CTEST_DRAW_EMPTY_RANGE;
        return low;
    }
    value = draw_from(draw, &range);
    return value <= above ? (int64_t)((uint64_t)base + value) : (int64_t)((uint64_t)base - (value - above));
}

/* A buffer is long enough for the bytes that are to take a constant. */
static size_t length_for_targets(const ctest_draw_t *draw, size_t length, size_t capacity) {
    const size_t start = draw->recorded->count;
    for (size_t i = 0; i < draw->target_count; i++) {
        const size_t position = draw->targets[i].position;
        if (position >= start && position - start < capacity && position - start >= length) {
            length = position - start + 1;
        }
    }
    return length;
}

/* Each byte is drawn as its value plus 1, and 0 ends the buffer: a draw taken out by the shrinker takes out one byte. */
size_t ctest_draw_bytes(ctest_draw_t *draw, unsigned char *buffer, size_t capacity) {
    const ctest_range_t range = {0, BYTE_VALUES, 1};
    size_t length = 0;
    size_t wanted = capacity;
    if (capacity >= CTEST_DRAWS_MAX - draw->recorded->count) {
        draw->fault = CTEST_DRAW_TOO_MANY;
        return 0;
    }
    if (draw->replayed == NULL) {
        wanted = length_for_targets(draw, (size_t)generate(draw, capacity), capacity);
    }
    while (length < capacity) {
        uint64_t value = 0;
        if (draw->replayed != NULL) {
            value = replayed(draw, BYTE_VALUES);
        } else if (length < wanted) {
            value = aimed(draw, &range, 1 + generate(draw, BYTE_VALUES - 1));
        }
        if (record(draw, &range, value) == 0) {
            break;
        }
        buffer[length] = (unsigned char)(value - 1);
        length++;
    }
    return length;
}

void ctest_reject(ctest_draw_t *draw) {
    draw->rejected = 1;
}

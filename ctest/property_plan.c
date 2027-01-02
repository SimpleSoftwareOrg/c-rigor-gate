/* ctest property tests: the cases after the fixed ones. Every combination of the draws when there are few; else cases in which
 * one draw, or two of them, take a value from the constants of the module's text (`--constants`). See docs/ctest.md. */
#include "property_internal.h"

#include <stdio.h>
#include <string.h>

enum {
    MOST_COMBINATIONS = 65536, /* more than these are not run */
    MOST_CONSTANT_CASES = 2000,
    MOST_AIMS = 1000,          /* of them with one draw at a constant */
    NEIGHBOUR_CASES = 750,     /* of the rest, when there are more pairs than cases: two draws that follow each other */
    FEW_PLACES = 4,            /* with at most this many draws a pair of constants is tried at all of them */
    MOST_CONSTANTS = 8192,     /* of all files together; the ones after them are not used */
    MOST_TRIED = 1 << 19,      /* how many times one property tries a pair of constants for its neighbours: a count, never a time */
    SLOTS = 2 * MOST_CONSTANTS,
    PLACES = 64,               /* the draws of a case that are aimed at a constant: the first ones */
    FILE_CAP = 1 << 17,
    DECIMAL = 10
};

typedef struct {
    size_t position;
    size_t constant;
} aim_t;

static ctest_constant_t g_constants[MOST_CONSTANTS];
static size_t g_constant_count;
static uint16_t g_slots[SLOTS]; /* finds a constant by its value: its place in g_constants plus 1; 0 is free */
static ctest_range_t g_widest[PLACES];
static size_t g_places;
static uint64_t g_combinations;
static aim_t g_aims[MOST_AIMS];
static size_t g_aim_count;
static size_t g_first; /* the pair that comes next: two of g_aims */
static size_t g_second;
static int g_every_pair;
static size_t g_fitting[MOST_CONSTANTS]; /* the constants that some draw can take, in the order of the list */
static size_t g_fitting_count;
static size_t g_shell; /* the pair of them that comes next for neighbours: the later of the two */
static size_t g_step;  /* the other one, and which of the two is drawn first */
static size_t g_place; /* with few draws: where the pair is tried next */
static size_t g_round; /* with many draws: how often every pair has had a place */
static size_t g_tried;

/* ------------------------------------------------------------------ the constants */

/* The slot of this value, or the free one where it belongs. Half of the slots stay free. */
static uint16_t *slot_of(ctest_constant_t value) {
    size_t at = (size_t)((value.magnitude * 0x9E3779B97F4A7C15ULL) >> 32) + (size_t)value.negative;
    for (;; at++) {
        uint16_t *slot = &g_slots[at % SLOTS];
        if (*slot == 0 || (g_constants[*slot - 1].magnitude == value.magnitude && g_constants[*slot - 1].negative == value.negative)) {
            return slot;
        }
    }
}

/* Adds a value unless one of the files before this one, the first `before` constants, had it. */
static void add_constant(ctest_constant_t value, size_t before) {
    uint16_t *slot = slot_of(value);
    if (g_constant_count >= MOST_CONSTANTS || (*slot != 0 && *slot <= before)) {
        return;
    }
    g_constants[g_constant_count] = value;
    g_constant_count++;
    if (*slot == 0) {
        *slot = (uint16_t)g_constant_count;
    }
}

/* A number in decimal that ends its line. Returns the start of the next line, or NULL. */
static const char *read_number(const char *text, uint64_t *value) {
    const char *at = text;
    *value = 0;
    while (*at >= '0' && *at <= '9') {
        if (__builtin_mul_overflow(*value, (uint64_t)DECIMAL, value) || __builtin_add_overflow(*value, (uint64_t)(*at - '0'), value)) {
            return NULL;
        }
        at++;
    }
    return at != text && *at == '\n' ? at + 1 : NULL;
}

static int read_constants(const char *text) {
    static const char head[] = "rigor-constants 1\n";
    static const char tail[] = "end ";
    const size_t before = g_constant_count;
    uint64_t count = 0;
    uint64_t wanted = 0;
    if (strncmp(text, head, sizeof head - 1) != 0) {
        return -1;
    }
    text += sizeof head - 1;
    while (strncmp(text, tail, sizeof tail - 1) != 0) {
        ctest_constant_t value = {0, text[0] == '-'};
        text = read_number(text + value.negative, &value.magnitude);
        if (text == NULL) {
            return -1;
        }
        count++;
        add_constant(value, before);
    }
    text = read_number(text + sizeof tail - 1, &wanted);
    return text != NULL && *text == '\0' && wanted == count ? 0 : -1;
}

int ctest_property_constants(const char *path) {
    static char text[FILE_CAP];
    FILE *file = fopen(path, "rb");
    size_t length;
    int whole;
    if (file == NULL) {
        return -1;
    }
    length = fread(text, 1, sizeof text, file);
    whole = ferror(file) == 0 && length < sizeof text;
    if (fclose(file) != 0 || !whole || memchr(text, '\0', length) != NULL) {
        return -1;
    }
    text[length] = '\0';
    return read_constants(text);
}

/* The number that draws `value` from this range (ctest_draw_between counts from the one nearest to 0). Returns 0, and leaves
 * `*number` as it was, when it is outside. */
int ctest_constant_fits(const ctest_range_t *range, ctest_constant_t value, uint64_t *number) {
    const uint64_t under = range->low < 0 ? 0 - (uint64_t)range->low : 0; /* how far the range goes below 0 */
    const uint64_t base = range->most < under ? range->most : under;
    uint64_t offset;
    uint64_t drawn;
    if (range->bytes && value.negative && value.magnitude <= 128) { /* a negative char is the byte with those bits */
        value.magnitude = 256 - value.magnitude;
        value.negative = 0;
    }
    if (value.negative ? value.magnitude > under : range->low > 0 && value.magnitude < (uint64_t)range->low) {
        return 0;
    }
    if (value.negative) {
        offset = under - value.magnitude;
    } else if (range->low > 0) {
        offset = value.magnitude - (uint64_t)range->low;
    } else if (__builtin_add_overflow(value.magnitude, under, &offset)) {
        return 0;
    }
    if (offset > range->most) {
        return 0;
    }
    drawn = offset >= base ? offset - base : (range->most - base) + (base - offset);
    if (range->bytes && drawn == range->most) { /* a byte is drawn as its value plus 1 */
        return 0;
    }
    *number = drawn + (range->bytes ? 1 : 0);
    return 1;
}

/* ------------------------------------------------------------------ what the fixed cases drew */

void ctest_plan_begin(void) {
    memset(g_widest, 0, sizeof g_widest);
    g_places = 0;
    g_combinations = 1;
}

void ctest_plan_note(const ctest_draws_t *drawn, const ctest_range_t *ranges) {
    uint64_t combinations = 1;
    for (size_t i = 0; i < drawn->count; i++) {
        if (i < PLACES && (i >= g_places || ranges[i].most > g_widest[i].most)) {
            g_widest[i] = ranges[i];
        }
        combinations = ranges[i].most >= MOST_COMBINATIONS ? MOST_COMBINATIONS + 1 : combinations * (ranges[i].most + 1);
        combinations = combinations > MOST_COMBINATIONS ? MOST_COMBINATIONS + 1 : combinations;
        if (combinations > MOST_COMBINATIONS && i >= PLACES) {
            break;
        }
        if (combinations > g_combinations) {
            g_combinations = combinations;
        }
    }
    if (drawn->count > g_places) {
        g_places = drawn->count < PLACES ? drawn->count : PLACES;
    }
}

/* ------------------------------------------------------------------ every combination */

unsigned ctest_plan_combinations(void) {
    return g_combinations <= MOST_COMBINATIONS ? MOST_COMBINATIONS : 0;
}

/* The next combination after the one drawn: its last draw that can be higher is, and the ones after it start from 0 again. */
int ctest_plan_next(ctest_draws_t *next, const ctest_draws_t *drawn, const ctest_range_t *ranges) {
    size_t last = drawn->count;
    while (last > 0 && drawn->values[last - 1] >= ranges[last - 1].most) {
        last--;
    }
    if (last == 0) {
        return 0;
    }
    memcpy(next->values, drawn->values, last * sizeof next->values[0]);
    next->values[last - 1]++;
    next->count = last;
    return 1;
}

/* ------------------------------------------------------------------ constants */

static int fits(size_t position, size_t constant) {
    uint64_t number;
    return ctest_constant_fits(&g_widest[position], g_constants[constant], &number);
}

static void find_fitting(void) {
    g_fitting_count = 0;
    for (size_t i = 0; i < g_constant_count; i++) {
        size_t position = 0;
        while (position < g_places && !fits(position, i)) {
            position++;
        }
        if (position < g_places) {
            g_fitting[g_fitting_count] = i;
            g_fitting_count++;
        }
    }
}

/* One draw at one constant each: every constant at some draw first, then each at the draw after it. */
static void find_aims(void) {
    g_aim_count = 0;
    for (size_t round = 0; round < g_places; round++) {
        for (size_t i = 0; i < g_fitting_count && g_aim_count < MOST_AIMS; i++) {
            const size_t position = (round + g_fitting[i]) % g_places;
            if (fits(position, g_fitting[i])) {
                g_aims[g_aim_count].position = position;
                g_aims[g_aim_count].constant = g_fitting[i];
                g_aim_count++;
            }
        }
    }
}

static int next_pair(void) {
    do {
        g_second++;
        if (g_second >= g_aim_count) {
            g_first++;
            g_second = g_first + 1;
        }
    } while (g_second < g_aim_count && g_aims[g_first].position == g_aims[g_second].position);
    return g_second < g_aim_count;
}

static void start_pairs(void) {
    g_first = 0;
    g_second = 0;
}

/* The next place of the pair of constants, or the next pair. The pairs of the first constants of the list come first: those of the
 * functions, then the ones beside them. */
static void next_neighbours(void) {
    const size_t places = g_places - 1;
    g_place++;
    if (places < FEW_PLACES && g_place < places) {
        return;
    }
    g_place = 0;
    g_step++;
    if (g_step > g_shell + g_shell) {
        g_step = 0;
        g_shell++;
    }
    if (places >= FEW_PLACES && g_shell >= g_fitting_count && g_round < places) {
        g_shell = 0;
        g_round++;
    }
}

/* With many draws each pair has one place, the next one each time, and another in each round. The pairs of all constants are
 * counted for it, so a constant that no draw can take moves no other pair. */
static size_t place_of(size_t first, size_t second) {
    const size_t later = first > second ? first : second;
    const size_t step = first > second ? first + 1 + second : first;
    const size_t number = g_round * g_constant_count * g_constant_count + later * later + step;
    return g_places - 1 < FEW_PLACES ? g_place : (number + g_round) % (g_places - 1);
}

/* Two draws that follow each other, each at a constant that fits. Returns 0 after the last, or when enough were tried. */
static int neighbours(ctest_target_t *targets) {
    while (g_places > 1 && g_shell < g_fitting_count && g_tried < MOST_TRIED) {
        const size_t first = g_fitting[g_step <= g_shell ? g_step : g_shell];
        const size_t second = g_fitting[g_step <= g_shell ? g_shell : g_step - g_shell - 1];
        const size_t place = place_of(first, second);
        next_neighbours();
        g_tried++;
        if (fits(place, first) && fits(place + 1, second)) {
            targets[0].position = place;
            targets[0].value = g_constants[first];
            targets[1].position = place + 1;
            targets[1].value = g_constants[second];
            return 1;
        }
    }
    return 0;
}

void ctest_plan_constants(void) {
    size_t pairs = 0;
    find_fitting();
    find_aims();
    start_pairs();
    while (g_aim_count + pairs <= MOST_CONSTANT_CASES && next_pair()) {
        pairs++;
    }
    g_every_pair = g_aim_count + pairs <= MOST_CONSTANT_CASES;
    start_pairs();
    g_shell = 0;
    g_step = 0;
    g_place = 0;
    g_round = 0;
    g_tried = 0;
}

static void aim(ctest_target_t *target, size_t index) {
    target->position = g_aims[index].position;
    target->value = g_constants[g_aims[index].constant];
}

/* The draws of case `number` (from 1) that take a constant: one, then two; 0 after the last case. When there are more pairs than
 * cases, some of draws that follow each other come first (the bytes of a word), and `random` picks the rest. */
size_t ctest_plan_targets(unsigned number, uint64_t random, ctest_target_t *targets) {
    if (number > MOST_CONSTANT_CASES || g_aim_count == 0) {
        return 0;
    }
    if (number <= g_aim_count) {
        aim(&targets[0], number - 1);
        return 1;
    }
    if (g_every_pair) {
        if (!next_pair()) {
            return 0;
        }
    } else if (number <= g_aim_count + NEIGHBOUR_CASES && neighbours(targets)) {
        return 2;
    } else {
        g_first = (size_t)(random % g_aim_count);
        g_second = (size_t)((random >> 32) % g_aim_count);
    }
    aim(&targets[0], g_first);
    aim(&targets[1], g_second);
    return targets[0].position == targets[1].position ? 1 : 2;
}

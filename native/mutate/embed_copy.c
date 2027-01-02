#include "embed_copy.h"

#include "bin2c.h"
#include "buffer.h"
#include "c_names.h"
#include "pytext.h"

#include <string.h>

enum { BYTE_VALUES = 256, TEXT_OF_BYTE = 4, HEXADECIMAL = 16, LETTER_TEN = 10 };

static const char header_opens[] = "#include \"";
static const char symbol_opens[] = "\n\nconst unsigned char ";
static const char array_starts[] = "] = {\n";
static const char array_opens[] = "] = {\n#ifdef RIGOR_SCAN_TYPES\n    0,\n#else\n";
static const char array_closes[] = "#endif\n};\n";

struct reading {
    struct arena *arena;
    struct text text;
    size_t place;
    struct text firsts;
};

static size_t place_of(const struct reading *reading, const char *words)
{
    size_t length = strlen(words);
    for (size_t place = reading->place; place + length <= reading->text.length; place++) {
        if (memcmp(reading->text.bytes + place, words, length) == 0) {
            return place;
        }
    }
    return reading->text.length;
}

static bool pass(struct reading *reading, const char *words)
{
    size_t place = place_of(reading, words);
    reading->place = place == reading->text.length ? place : place + strlen(words);
    return place != reading->text.length;
}

static struct text up_to(const struct reading *reading, const char *words)
{
    return (struct text){reading->text.bytes + reading->place, place_of(reading, words) - reading->place};
}

static int digit_of(char letter)
{
    if (letter >= '0' && letter <= '9') {
        return letter - '0';
    }
    return letter >= 'a' && letter <= 'f' ? letter - 'a' + LETTER_TEN : 0;
}

static struct text read_bytes(struct reading *reading, struct text array)
{
    bool used[BYTE_VALUES] = {false};
    char *bytes = arena_allocate(reading->arena, array.length);
    char *firsts = arena_allocate(reading->arena, BYTE_VALUES);
    struct text data = {bytes, 0};
    reading->firsts = (struct text){firsts, 0};
    for (size_t place = 0; place + TEXT_OF_BYTE <= array.length; place++) {
        if (array.bytes[place] != '0' || array.bytes[place + 1] != 'x') {
            continue;
        }
        int value = digit_of(array.bytes[place + 2]) * HEXADECIMAL + digit_of(array.bytes[place + 3]);
        bytes[data.length++] = (char)value;
        if (!used[value]) {
            used[value] = true;
            firsts[reading->firsts.length++] = (char)value;
        }
        place += TEXT_OF_BYTE - 1;
    }
    return data;
}

static bool is_generated(const struct reading *reading, struct embed_source *embed)
{
    if (embed->data.length == 0 || !c_name_is_identifier(embed->symbol)) {
        return false;
    }
    if (text_equal(bin2c_source(reading->arena, embed), reading->text)) {
        return true;
    }
    embed->data.length--;
    embed->ends_with_nul = embed->data.bytes[embed->data.length] == '\0';
    return embed->ends_with_nul && text_equal(bin2c_source(reading->arena, embed), reading->text);
}

static void add_firsts(struct buffer *out, struct text firsts)
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < firsts.length; i++) {
        unsigned char value = (unsigned char)firsts.bytes[i];
        buffer_add_string(out, "0x");
        buffer_add_byte(out, digits[value / HEXADECIMAL]);
        buffer_add_byte(out, digits[value % HEXADECIMAL]);
        buffer_add_string(out, ",\n");
    }
}

static bool read_source(struct reading *reading, struct text *array)
{
    struct embed_source embed = {.ends_with_nul = false};
    bool opens = pass(reading, header_opens);
    embed.header = up_to(reading, "\"");
    opens = opens && pass(reading, symbol_opens);
    embed.symbol = up_to(reading, "[");
    if (!opens || !pass(reading, array_opens)) {
        return false;
    }
    *array = up_to(reading, array_closes);
    embed.data = read_bytes(reading, *array);
    return reading->firsts.length < embed.data.length && is_generated(reading, &embed);
}

static struct text tail_with(struct arena *arena, struct text declaration, struct text array, struct text closing)
{
    struct text opened = text_concat(arena, declaration, text_of(array_starts));
    return text_concat(arena, text_concat(arena, opened, array), closing);
}

static struct text text_of_firsts(struct arena *arena, struct text firsts)
{
    struct buffer out;
    buffer_start(&out, arena);
    add_firsts(&out, firsts);
    return buffer_text(&out);
}

bool embed_copy_make(struct arena *arena, struct text source, struct embed_copy *copy)
{
    struct reading reading = {.arena = arena, .text = source};
    struct text array;
    if (!read_source(&reading, &array)) {
        return false;
    }
    size_t opened = reading.place;
    reading.place = 0;
    size_t declared = place_of(&reading, symbol_opens) + 2;
    struct text declaration = text_slice(source, declared, opened - (sizeof array_opens - 1));
    struct text closing = text_from(source, opened + array.length);
    struct text shorter = text_of_firsts(arena, reading.firsts);
    struct text after = text_from(closing, sizeof "#endif\n" - 1);
    copy->opening = text_concat(arena, declaration, text_of("] = {"));
    copy->text = text_concat(arena, text_concat(arena, text_slice(source, 0, opened), shorter), closing);
    copy->whole_tail = tail_with(arena, declaration, array, after);
    copy->tail = tail_with(arena, declaration, shorter, after);
    return true;
}

static bool is_space(char letter)
{
    return letter == ' ' || letter == '\n';
}

static bool is_marker(struct text text, size_t place)
{
    size_t digits = place + 2;
    while (digits < text.length && text.bytes[digits] >= '0' && text.bytes[digits] <= '9') {
        digits++;
    }
    return digits > place + 2 && text_starts_with(text_from(text, place), text_of("# ")) && text_starts_with(text_from(text, digits), text_of(" \""));
}

static size_t end_of_line(struct text text, size_t place)
{
    while (place < text.length && text.bytes[place] != '\n') {
        place++;
    }
    return place;
}

static struct text plain(struct arena *arena, struct text text)
{
    char *bytes = arena_allocate(arena, text.length);
    struct text made = {bytes, 0};
    bool line_starts = true;
    for (size_t place = 0; place < text.length; place++) {
        if (line_starts && is_marker(text, place)) {
            place = end_of_line(text, place);
        }
        bool space = place == text.length || is_space(text.bytes[place]);
        line_starts = space && (place == text.length || text.bytes[place] == '\n');
        if (!space) {
            bytes[made.length++] = text.bytes[place];
        } else if (made.length > 0 && bytes[made.length - 1] != ' ') {
            bytes[made.length++] = ' ';
        }
    }
    return made;
}

static size_t last_place(struct text text, struct text words)
{
    for (size_t place = text.length; place >= words.length; place--) {
        if (memcmp(text.bytes + place - words.length, words.bytes, words.length) == 0) {
            return place - words.length;
        }
    }
    return text.length;
}

bool embed_copy_agrees(struct arena *arena, const struct embed_copy *copy, struct text printed_whole, struct text printed_copy)
{
    size_t whole = last_place(printed_whole, copy->opening);
    size_t part = last_place(printed_copy, copy->opening);
    if (whole == printed_whole.length || !text_equal(text_slice(printed_whole, 0, whole), text_slice(printed_copy, 0, part))) {
        return false;
    }
    return text_equal(plain(arena, text_from(printed_whole, whole)), plain(arena, copy->whole_tail)) &&
           text_equal(plain(arena, text_from(printed_copy, part)), plain(arena, copy->tail));
}

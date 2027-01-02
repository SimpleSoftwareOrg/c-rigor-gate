#include "embedded.h"

#include "bin2c.h"
#include "buffer.h"
#include "c_names.h"
#include "file_io.h"
#include "json.h"
#include "native_text.h"
#include "overlay.h"
#include "scratch.h"

#include <string.h>

enum { BYTE_VALUES = 256, TEXT_OF_BYTE = 4, HEXADECIMAL = 16, LETTER_TEN = 10, BYTES_PER_LINE = 16 };

static const char header_opens[] = "#include \"";
static const char symbol_opens[] = "\n\nconst unsigned char ";
static const char array_opens[] = "] = {\n#ifdef RIGOR_SCAN_TYPES\n    0,\n#else\n";
static const char array_closes[] = "#endif\n};\n";

struct reading {
    struct arena *arena;
    struct text text;
    size_t place;
    struct text symbol;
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
        buffer_add_byte(out, ',');
        if (i % BYTES_PER_LINE == BYTES_PER_LINE - 1 || i + 1 == firsts.length) {
            buffer_add_byte(out, '\n');
        }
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
    reading->symbol = embed.symbol;
    *array = up_to(reading, array_closes);
    embed.data = read_bytes(reading, *array);
    return reading->firsts.length < embed.data.length && is_generated(reading, &embed);
}

static void refuse_macros(struct buffer *out, struct text symbol)
{
    static const char *const words[] = {"const", "unsigned", "char", "size_t", "RIGOR_SCAN_TYPES"};
    buffer_add_string(out, "#if defined(");
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) {
        buffer_add_string(out, words[i]);
        buffer_add_string(out, ") || defined(");
    }
    buffer_add_text(out, symbol);
    buffer_add_string(out, ") || defined(");
    buffer_add_text(out, symbol);
    buffer_add_string(out, "_len)\n#error \"a macro of a header changes what follows\"\n#endif\n");
}

static bool shorten(struct reading *reading, struct text *shorter)
{
    struct text array;
    if (!read_source(reading, &array)) {
        return false;
    }
    size_t opened = reading->place;
    reading->place = 0;
    size_t declared = place_of(reading, symbol_opens) + 1;
    struct buffer out;
    buffer_start(&out, reading->arena);
    buffer_add_text(&out, (struct text){reading->text.bytes, declared});
    refuse_macros(&out, reading->symbol);
    buffer_add_text(&out, (struct text){reading->text.bytes + declared, opened - declared});
    add_firsts(&out, reading->firsts);
    buffer_add_text(&out, (struct text){array.bytes + array.length, reading->text.length - opened - array.length});
    *shorter = buffer_text(&out);
    return true;
}

static bool write_copy(struct work work, struct embedded *embedded, struct text shorter)
{
    const char *copy = scratch_path(work.arena, embedded->scratch, "embedded.c");
    struct json_value *names = json_new(work.arena, JSON_ARRAY);
    json_append(work.arena, names, json_string(work.arena, native_text_decode(work.arena, embedded->source)));
    embedded->overlay = scratch_path(work.arena, embedded->scratch, "overlay.json");
    embedded->data = shorter;
    return file_write_atomic(work.arena, copy, shorter, work.failure) && overlay_write(work, embedded->overlay, names, copy);
}

bool embedded_open(struct work work, const char *source, struct embedded *embedded)
{
    struct reading reading = {.arena = work.arena};
    struct text shorter;
    *embedded = (struct embedded){.source = source};
    if (!file_read(work.arena, source, &reading.text, work.failure)) {
        return false;
    }
    embedded->whole = reading.text;
    embedded->data = reading.text;
    if (!shorten(&reading, &shorter)) {
        return true;
    }
    return scratch_open(work, &embedded->scratch) && write_copy(work, embedded, shorter);
}

void embedded_read_whole(struct embedded *embedded)
{
    embedded->overlay = NULL;
    embedded->data = embedded->whole;
}

bool embedded_close(struct work work, const struct embedded *embedded)
{
    return embedded->scratch.length == 0 || scratch_close(work, embedded->scratch);
}

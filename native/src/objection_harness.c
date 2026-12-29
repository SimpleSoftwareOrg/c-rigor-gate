#include "objection_internal.h"

#include "buffer.h"

static bool include_letter(unsigned char byte)
{
    return (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') || (byte >= '0' && byte <= '9');
}

static bool include_mark(unsigned char byte)
{
    return byte == '_' || byte == '-' || byte == '.' || byte == '/';
}

static bool include_safe(struct text name)
{
    if (name.length == 0 || name.length > 256) {
        return false;
    }
    for (size_t i = 0; i < name.length; i++) {
        unsigned char byte = (unsigned char)name.bytes[i];
        if (!include_letter(byte) && !include_mark(byte)) {
            return false;
        }
    }
    return true;
}

static void add_preamble(struct buffer *out, const struct objection_harness *harness)
{
    buffer_add_string(out, "#define _POSIX_C_SOURCE 200809L\n");
    buffer_add_string(out, "#define CTEST_PROMISE_PROVE 1\n");
    buffer_add_string(out, "#include \"ctest/promise.h\"\n");
    if (harness->promise_source.length > 0) {
        buffer_add_string(out, "#pragma clang diagnostic push\n#pragma clang diagnostic ignored \"-Wunused-function\"\n");
        buffer_add_text(out, harness->promise_source);
        buffer_add_byte(out, '\n');
        buffer_add_string(out, "#pragma clang diagnostic pop\n");
    } else {
        buffer_add_string(out, "#include \"");
        buffer_add_text(out, harness->promise_include);
        buffer_add_string(out, "\"\n");
    }
    buffer_add_string(out, "#include <errno.h>\n#include <stddef.h>\n#include <stdint.h>\n");
    buffer_add_string(out, "#include <string.h>\n#include <unistd.h>\n");
    buffer_add_string(out, "enum { OBJECTION_OUTSIDE = 0, OBJECTION_CONFIRMED = 1, OBJECTION_NOT_CONFIRMED = 2 };\n");
    buffer_add_string(out, "#define OBJECTION_RESULT(condition) \\\n");
    buffer_add_string(out, "    do { return (condition) ? OBJECTION_NOT_CONFIRMED : OBJECTION_CONFIRMED; } while (0)\n");
}

static void add_classify(struct buffer *out, struct text function, struct text initializer)
{
    buffer_add_string(out, "static int objection_classify(void)\n{\n    struct ");
    buffer_add_text(out, function);
    buffer_add_string(out, "_given given = ");
    buffer_add_text(out, initializer);
    buffer_add_string(out, ";\n    struct ");
    buffer_add_text(out, function);
    buffer_add_string(out, "_got got;\n    memset(&got, 0, sizeof got);\n    (void)");
    buffer_add_text(out, function);
    buffer_add_string(out, "_draw;\n    CTEST_PROMISE_STEPS(");
    buffer_add_text(out, function);
    buffer_add_string(out, "_requires, ");
    buffer_add_text(out, function);
    buffer_add_string(out, "_run, ");
    buffer_add_text(out, function);
    buffer_add_string(out, "_ensures, given, got, return OBJECTION_OUTSIDE;, OBJECTION_RESULT);\n");
    buffer_add_string(out, "    return OBJECTION_OUTSIDE;\n}\n");
}

static void add_word_function(struct buffer *out)
{
    buffer_add_string(out, "static const char *objection_word(int outcome)\n{\n");
    buffer_add_string(out, "    if (outcome == OBJECTION_CONFIRMED) { return \"confirmed\"; }\n");
    buffer_add_string(out, "    if (outcome == OBJECTION_NOT_CONFIRMED) { return \"not-confirmed\"; }\n");
    buffer_add_string(out, "    return \"outside\";\n}\n");
}

static void add_record_function(struct buffer *out)
{
    buffer_add_string(out, "static int objection_write_record(int fd, const char *nonce, const char *word)\n{\n");
    buffer_add_string(out, "    char record[256];\n    size_t offset = 0;\n");
    buffer_add_string(out, "    size_t nonce_length = strlen(nonce);\n    size_t word_length = strlen(word);\n");
    buffer_add_string(out, "    if (nonce_length == 0 || nonce_length > 64) { return 2; }\n");
    buffer_add_string(out, "    if (sizeof \"rigor-objection/1 \" + nonce_length + word_length + 1 > sizeof record) { return 2; }\n");
    buffer_add_string(out, "    for (size_t i = 0; i < nonce_length; i++) {\n");
    buffer_add_string(out, "        char letter = nonce[i];\n");
    buffer_add_string(out, "        if (!((letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'f'))) { return 2; }\n");
    buffer_add_string(out, "    }\n    memcpy(record, \"rigor-objection/1 \", 18);\n    offset = 18;\n");
    buffer_add_string(out, "    memcpy(record + offset, nonce, nonce_length);\n    offset += nonce_length;\n");
    buffer_add_string(out, "    record[offset++] = ' ';\n    memcpy(record + offset, word, word_length);\n    offset += word_length;\n");
    buffer_add_string(out, "    record[offset++] = '\\n';\n    size_t done = 0;\n");
    buffer_add_string(out, "    while (done < offset) {\n");
    buffer_add_string(out, "        ssize_t got = write(fd, record + done, offset - done);\n");
    buffer_add_string(out, "        if (got < 0 && errno == EINTR) { continue; }\n");
    buffer_add_string(out, "        if (got <= 0) { return 2; }\n        done += (size_t)got;\n");
    buffer_add_string(out, "    }\n    return 0;\n}\n");
}

static void add_parse_fd(struct buffer *out)
{
    buffer_add_string(out, "static int objection_fd(const char *word, int *descriptor)\n{\n");
    buffer_add_string(out, "    int value = 0;\n    if (word[0] == '\\0') { return 0; }\n");
    buffer_add_string(out, "    for (size_t i = 0; word[i] != '\\0'; i++) {\n");
    buffer_add_string(out, "        if (word[i] < '0' || word[i] > '9') { return 0; }\n");
    buffer_add_string(out, "        value = value * 10 + (word[i] - '0');\n");
    buffer_add_string(out, "        if (value > 1024) { return 0; }\n    }\n");
    buffer_add_string(out, "    *descriptor = value;\n    return 1;\n}\n");
}

static void add_main(struct buffer *out)
{
    buffer_add_string(out, "int main(int argument_count, char **arguments)\n{\n");
    buffer_add_string(out, "    int descriptor = 0;\n");
    buffer_add_string(out, "    if (argument_count != 3 || !objection_fd(arguments[1], &descriptor)) { return 2; }\n");
    buffer_add_string(out, "    int outcome = objection_classify();\n");
    buffer_add_string(out, "    return objection_write_record(descriptor, arguments[2], objection_word(outcome));\n}\n");
}

static bool harness_valid(const struct objection_harness *harness, struct objection_problem *problem)
{
    const struct objection *objection = harness->objection;
    if (!objection_identifier(objection->function) || objection->function.length > OBJECTION_FUNCTION_MAX) {
        objection_refuse(problem, text_of("function"), text_of("function is not a C identifier"));
        return false;
    }
    if (harness->promise_source.length == 0 && !include_safe(harness->promise_include)) {
        objection_refuse(problem, text_of("promise"), text_of("promise include is not a plain path"));
        return false;
    }
    return true;
}

bool objection_harness_source(struct arena *arena, const struct objection_harness *harness, struct text *source,
                              struct objection_problem *problem)
{
    const struct objection *objection = harness->objection;
    struct text initializer;
    if (!harness_valid(harness, problem) || !objection_initializer(arena, objection->given, &initializer, problem)) {
        return false;
    }
    struct buffer out;
    buffer_start(&out, arena);
    add_preamble(&out, harness);
    if (!objection_checks(&out, objection->function, objection->given, problem)) {
        return false;
    }
    add_classify(&out, objection->function, initializer);
    add_word_function(&out);
    add_record_function(&out);
    add_parse_fd(&out);
    add_main(&out);
    *source = buffer_text(&out);
    return true;
}

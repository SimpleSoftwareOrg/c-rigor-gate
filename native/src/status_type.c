#include "status_type.h"

static bool is_identifier(struct text word)
{
    for (size_t i = 0; i < word.length; i++) {
        char byte = word.bytes[i];
        bool letter = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || byte == '_';
        if (!letter && !(i > 0 && byte >= '0' && byte <= '9')) {
            return false;
        }
    }
    return word.length > 0;
}

static bool is_language_word(struct text word)
{
    static const char *const words[] = {"_Bool", "bool", "char", "const", "double", "enum", "float", "int",
                                        "long", "short", "signed", "struct", "union", "unsigned", "void", "volatile"};
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) {
        if (text_is(word, words[i])) {
            return true;
        }
    }
    return false;
}

bool status_type_is_named(const struct json_value *value)
{
    enum { TAG_LENGTH = 5 };
    if (value->kind != JSON_STRING) {
        return false;
    }
    bool tagged = text_starts_with(value->string, text_of("enum "));
    struct text name = value->string;
    if (tagged) {
        name = (struct text){name.bytes + TAG_LENGTH, name.length - TAG_LENGTH};
    }
    return is_identifier(name) && !is_language_word(name);
}

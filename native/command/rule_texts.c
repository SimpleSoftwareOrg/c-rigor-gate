#include "rule_texts.h"

#include "buffer.h"
#include "file_io.h"
#include "gate_files.h"
#include "pycheck.h"
#include "toml_document.h"

static const char file_name[] = "rule-texts.toml";

static bool refuse(struct pyaccess access, const char *why, struct text what)
{
    struct buffer message;
    buffer_start(&message, access.arena);
    buffer_add_string(&message, file_name);
    buffer_add_string(&message, why);
    buffer_add_text(&message, what);
    return pyaccess_raise(access, "InternalError", buffer_text(&message));
}

static bool is_sentence(const struct json_value *entry, const char *key)
{
    const struct json_value *value = json_get_literal(entry, key);
    return value->kind == JSON_STRING && value->string.length > 0;
}

static bool is_entry(const struct json_value *entry)
{
    static const char *const keys[] = {"gates", "meaning", "repair"};
    if (entry->kind != JSON_OBJECT || !pycheck_exact_keys(entry, (struct name_list){keys, sizeof keys / sizeof keys[0]})) {
        return false;
    }
    const struct json_value *gates = json_get_literal(entry, "gates");
    return json_is_string_list(gates) && gates->count > 0 && is_sentence(entry, "meaning") && is_sentence(entry, "repair");
}

static bool check_table(struct pyaccess access, const struct json_value *document)
{
    static const char *const keys[] = {"schema", "rule"};
    if (document->kind != JSON_OBJECT || !pycheck_exact_keys(document, (struct name_list){keys, sizeof keys / sizeof keys[0]})) {
        return refuse(access, ": the keys are exactly schema and rule", text_of(""));
    }
    const struct json_value *schema = json_get_literal(document, "schema");
    const struct json_value *rules = json_get_literal(document, "rule");
    if (!json_is_integer(schema) || !json_number_equals(schema, 1) || rules->kind != JSON_OBJECT) {
        return refuse(access, ": schema must be 1 and rule a table", text_of(""));
    }
    for (size_t i = 0; i < rules->count; i++) {
        if (!is_entry(rules->members[i].value)) {
            return refuse(access, ": an entry has exactly the keys gates, meaning and repair, none of them empty: ", rules->members[i].key);
        }
    }
    return true;
}

bool rule_texts_load(struct pyaccess access, const struct json_value **rules)
{
    const char *path = NULL;
    struct text bytes;
    struct json_value *document = NULL;
    if (!gate_files_path((struct signing){access.arena, access.failure}, file_name, &path) ||
        !file_read(access.arena, path, &bytes, access.failure) || !toml_document_parse(access, bytes, text_of(file_name), &document) ||
        !check_table(access, document)) {
        return false;
    }
    *rules = json_get_literal(document, "rule");
    return true;
}

bool rule_texts_find(const struct json_value *rules, struct text rule, struct rule_text *entry)
{
    const struct json_value *found = json_get(rules, rule);
    if (found == NULL) {
        return false;
    }
    entry->gates = json_get_literal(found, "gates");
    entry->meaning = json_get_literal(found, "meaning")->string;
    entry->repair = json_get_literal(found, "repair")->string;
    return true;
}

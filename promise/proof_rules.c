#include "proof_rules.h"

#include "limits.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static char g_proof_error[PROMISE_REASON_MAX];
static char g_proof_property[PROMISE_PROP_MAX];
static char g_proof_name[PROMISE_NAME_MAX];

static bool contains_word(const char *text, const char *word)
{
    size_t length = strlen(word);
    for (const char *cursor = text; *cursor != '\0'; cursor++) {
        size_t idx = 0U;
        while (idx < length && cursor[idx] != '\0' &&
               tolower((unsigned char)cursor[idx]) == tolower((unsigned char)word[idx])) {
            idx++;
        }
        if (idx == length) {
            return true;
        }
    }
    return false;
}

static bool has_change_word(const char *text)
{
    static const char *const words[] = {
        "chang", "replac", "ignor", "conflict", "redefin", "already defined", "duplicate", "multiple definition",
        "defined twice"
    };
    for (size_t idx = 0U; idx < sizeof words / sizeof words[0]; idx++) {
        if (contains_word(text, words[idx])) {
            return true;
        }
    }
    return false;
}

bool promise_conflict_text(const char *text)
{
    if (text == NULL) {
        return false;
    }
    if (!has_change_word(text)) {
        return false;
    }
    return contains_word(text, "definition") || contains_word(text, "declaration") ||
           contains_word(text, "defined") || contains_word(text, "conflict");
}

static void extract_no_body(const char *property, char *out, size_t cap)
{
    const char *marker = strstr(property, ".no-body.");
    const char *start = marker == NULL ? property : marker + 9;
    size_t length = strlen(start);
    if (length >= cap) {
        length = cap - 1U;
    }
    memcpy(out, start, length);
    out[length] = '\0';
}

bool promise_check_no_body_result(const json_doc_t *doc, uint32_t result_id, const char **error)
{
    const json_node_t *result = json_get(doc, result_id);
    if (result == NULL || result->kind != JSON_ARRAY) {
        return true;
    }
    for (uint32_t item = result->first_child; item != JSON_NONE; item = json_get(doc, item)->next_sibling) {
        uint32_t prop_id = json_obj_find(doc, item, "property");
        const json_node_t *prop = json_get(doc, prop_id);
        if (prop == NULL || prop->kind != JSON_STRING) {
            continue;
        }
        (void)json_copy_string(doc, prop->val_off, prop->val_len, g_proof_property, sizeof g_proof_property);
        if (strstr(g_proof_property, ".no-body.") == NULL) {
            continue;
        }
        extract_no_body(g_proof_property, g_proof_name, sizeof g_proof_name);
        if (strcmp(g_proof_name, "__builtin_trap") == 0) {
            continue;
        }
        (void)snprintf(g_proof_error, sizeof g_proof_error, "missing body for function %s", g_proof_name);
        *error = g_proof_error;
        return false;
    }
    return true;
}

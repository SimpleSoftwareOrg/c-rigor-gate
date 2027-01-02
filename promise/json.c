/* Iterative, strict JSON parser for CBMC `--json-ui` output. */
#include "json.h"
#include "limits.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t container;
    uint32_t last_child;
    bool is_object;
    bool expect_key;
    bool expect_colon;
    bool expect_value;
    bool expect_comma;
    uint32_t pending_key_off;
    uint32_t pending_key_len;
} json_frame_t;

typedef struct {
    const char *text;
    size_t len;
    size_t pos;
    uint32_t count;
    uint32_t cap;
    json_node_t *nodes;
    uint32_t depth;
    const char *error;
} json_parser_t;

static json_frame_t g_frames[PROMISE_JSON_MAX_DEPTH];
static json_parser_t g_parser;
static json_node_t *g_node_pool;
static size_t g_node_pool_cap;
static char g_json_error[PROMISE_REASON_MAX];
static const char *g_last_json_error = "prover output is not valid JSON";

const char *json_last_error(void)
{
    return g_last_json_error;
}

static bool json_fail(json_parser_t *parser, const char *message)
{
    if (parser->error == NULL) {
        parser->error = message;
    }
    return false;
}

static bool json_fail_limit(json_parser_t *parser, const char *what, unsigned long limit)
{
    if (parser->error == NULL) {
        (void)snprintf(g_json_error, sizeof g_json_error, "prover JSON output exceeds the %s limit of %lu", what, limit);
        parser->error = g_json_error;
    }
    return false;
}

static void skip_ws(json_parser_t *parser)
{
    while (parser->pos < parser->len) {
        char ch = parser->text[parser->pos];
        if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
            break;
        }
        parser->pos++;
    }
}

static bool is_hex(char ch)
{
    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
}

/* The prover writes most control characters of a text as they are, so they are no damage here. */
static bool scan_string(json_parser_t *parser, uint32_t *out_off, uint32_t *out_len)
{
    if (parser->pos >= parser->len || parser->text[parser->pos] != '"') {
        return json_fail(parser, "prover output is not valid JSON");
    }
    parser->pos++;
    size_t start = parser->pos;
    while (parser->pos < parser->len) {
        unsigned char ch = (unsigned char)parser->text[parser->pos];
        if (ch == '"') {
            *out_off = (uint32_t)start;
            *out_len = (uint32_t)(parser->pos - start);
            parser->pos++;
            return true;
        }
        if (ch == '\\') {
            parser->pos++;
            if (parser->pos >= parser->len) {
                return json_fail(parser, "prover output is truncated inside a string");
            }
            char esc = parser->text[parser->pos];
            if (esc == 'u') {
                if (parser->pos + 4U >= parser->len) {
                    return json_fail(parser, "prover output is truncated inside a string");
                }
                for (size_t i = 1U; i <= 4U; i++) {
                    if (!is_hex(parser->text[parser->pos + i])) {
                        return json_fail(parser, "prover output is not valid JSON");
                    }
                }
                parser->pos += 4U;
            } else if (esc != '"' && esc != '\\' && esc != '/' && esc != 'b' && esc != 'f' &&
                       esc != 'n' && esc != 'r' && esc != 't') {
                return json_fail(parser, "prover output is not valid JSON");
            }
        }
        parser->pos++;
    }
    return json_fail(parser, "prover output is truncated inside a string");
}

static bool scan_digits(json_parser_t *parser, bool required)
{
    size_t start = parser->pos;
    while (parser->pos < parser->len && parser->text[parser->pos] >= '0' && parser->text[parser->pos] <= '9') {
        parser->pos++;
    }
    return !required || parser->pos > start;
}

static bool scan_number(json_parser_t *parser, uint32_t *out_off, uint32_t *out_len)
{
    size_t start = parser->pos;
    if (parser->pos < parser->len && parser->text[parser->pos] == '-') {
        parser->pos++;
    }
    if (parser->pos >= parser->len) {
        return json_fail(parser, "prover output is truncated inside a number");
    }
    if (parser->text[parser->pos] == '0') {
        parser->pos++;
    } else if (parser->text[parser->pos] >= '1' && parser->text[parser->pos] <= '9') {
        (void)scan_digits(parser, true);
    } else {
        return json_fail(parser, "prover output is not valid JSON");
    }
    if (parser->pos < parser->len && parser->text[parser->pos] == '.') {
        parser->pos++;
        if (parser->pos >= parser->len) {
            return json_fail(parser, "prover output is truncated inside a number");
        }
        if (!scan_digits(parser, true)) {
            return json_fail(parser, "prover output is not valid JSON");
        }
    }
    if (parser->pos < parser->len && (parser->text[parser->pos] == 'e' || parser->text[parser->pos] == 'E')) {
        parser->pos++;
        if (parser->pos < parser->len && (parser->text[parser->pos] == '+' || parser->text[parser->pos] == '-')) {
            parser->pos++;
        }
        if (parser->pos >= parser->len) {
            return json_fail(parser, "prover output is truncated inside a number");
        }
        if (!scan_digits(parser, true)) {
            return json_fail(parser, "prover output is not valid JSON");
        }
    }
    *out_off = (uint32_t)start;
    *out_len = (uint32_t)(parser->pos - start);
    return true;
}

static bool match_literal(json_parser_t *parser, const char *lit)
{
    size_t len = strlen(lit);
    if (parser->pos + len > parser->len) {
        return json_fail(parser, "prover output is truncated");
    }
    if (memcmp(parser->text + parser->pos, lit, len) != 0) {
        return json_fail(parser, "prover output is not valid JSON");
    }
    parser->pos += len;
    return true;
}

static bool grow_nodes(json_parser_t *parser)
{
    if (parser->count < parser->cap) {
        return true;
    }
    if (parser->count >= PROMISE_JSON_MAX_NODES) {
        return json_fail_limit(parser, "node", (unsigned long)PROMISE_JSON_MAX_NODES);
    }
    size_t next = g_node_pool_cap == 0U ? 1024U : g_node_pool_cap * 2U;
    if (next > (size_t)PROMISE_JSON_MAX_NODES) {
        next = PROMISE_JSON_MAX_NODES;
    }
    if (next <= g_node_pool_cap) {
        return json_fail_limit(parser, "node", (unsigned long)PROMISE_JSON_MAX_NODES);
    }
    if (next > SIZE_MAX / sizeof(json_node_t)) {
        return json_fail(parser, "cannot allocate memory for JSON nodes");
    }
    json_node_t *grown = realloc(g_node_pool, next * sizeof *grown);
    if (grown == NULL) {
        return json_fail(parser, "cannot allocate memory for JSON nodes");
    }
    g_node_pool = grown;
    g_node_pool_cap = next;
    parser->nodes = g_node_pool;
    parser->cap = (uint32_t)next;
    return true;
}

static uint32_t alloc_node(json_parser_t *parser, json_kind_t kind, uint32_t off, uint32_t len)
{
    if (!grow_nodes(parser)) {
        return JSON_NONE;
    }
    uint32_t id = parser->count++;
    json_node_t *node = &parser->nodes[id];
    node->kind = kind;
    node->key_off = 0U;
    node->key_len = 0U;
    node->val_off = off;
    node->val_len = len;
    node->first_child = JSON_NONE;
    node->next_sibling = JSON_NONE;
    return id;
}

static void attach_child(json_parser_t *parser, uint32_t child_id)
{
    if (parser->depth == 0U) {
        return;
    }
    json_frame_t *frame = &g_frames[parser->depth - 1U];
    if (frame->is_object) {
        parser->nodes[child_id].key_off = frame->pending_key_off;
        parser->nodes[child_id].key_len = frame->pending_key_len;
        frame->pending_key_off = 0U;
        frame->pending_key_len = 0U;
    }
    if (frame->last_child == JSON_NONE) {
        parser->nodes[frame->container].first_child = child_id;
    } else {
        parser->nodes[frame->last_child].next_sibling = child_id;
    }
    frame->last_child = child_id;
    frame->expect_value = false;
    frame->expect_comma = true;
}

static bool push_container(json_parser_t *parser, json_kind_t kind, bool is_object)
{
    if (parser->depth >= PROMISE_JSON_MAX_DEPTH) {
        return json_fail_limit(parser, "nesting depth", (unsigned long)PROMISE_JSON_MAX_DEPTH);
    }
    uint32_t id = alloc_node(parser, kind, 0U, 0U);
    if (id == JSON_NONE) {
        return false;
    }
    attach_child(parser, id);
    json_frame_t *frame = &g_frames[parser->depth++];
    frame->container = id;
    frame->last_child = JSON_NONE;
    frame->is_object = is_object;
    frame->expect_key = is_object;
    frame->expect_colon = false;
    frame->expect_value = !is_object;
    frame->expect_comma = false;
    frame->pending_key_off = 0U;
    frame->pending_key_len = 0U;
    parser->pos++;
    return true;
}

static bool parse_value(json_parser_t *parser)
{
    if (parser->pos >= parser->len) {
        return json_fail(parser, "prover output is truncated");
    }
    char ch = parser->text[parser->pos];
    if (ch == '{') {
        return push_container(parser, JSON_OBJECT, true);
    }
    if (ch == '[') {
        return push_container(parser, JSON_ARRAY, false);
    }
    uint32_t off = 0U;
    uint32_t len = 0U;
    json_kind_t kind = JSON_NULL;
    if (ch == '"') {
        if (!scan_string(parser, &off, &len)) {
            return false;
        }
        kind = JSON_STRING;
    } else if (ch == '-' || (ch >= '0' && ch <= '9')) {
        if (!scan_number(parser, &off, &len)) {
            return false;
        }
        kind = JSON_NUMBER;
    } else if (ch == 't') {
        off = (uint32_t)parser->pos;
        if (!match_literal(parser, "true")) {
            return false;
        }
        len = 4U;
        kind = JSON_BOOL;
    } else if (ch == 'f') {
        off = (uint32_t)parser->pos;
        if (!match_literal(parser, "false")) {
            return false;
        }
        len = 5U;
        kind = JSON_BOOL;
    } else if (ch == 'n') {
        off = (uint32_t)parser->pos;
        if (!match_literal(parser, "null")) {
            return false;
        }
        len = 4U;
        kind = JSON_NULL;
    } else {
        return json_fail(parser, "prover output is not valid JSON");
    }
    uint32_t id = alloc_node(parser, kind, off, len);
    if (id == JSON_NONE) {
        return false;
    }
    attach_child(parser, id);
    return true;
}

static bool step_frame(json_parser_t *parser, bool *done)
{
    json_frame_t *frame = &g_frames[parser->depth - 1U];
    if (parser->pos >= parser->len) {
        return json_fail(parser, "prover output is truncated");
    }
    char ch = parser->text[parser->pos];
    if (frame->expect_comma) {
        if (ch == (frame->is_object ? '}' : ']')) {
            parser->pos++;
            parser->depth--;
            *done = (parser->depth == 0U);
            return true;
        }
        if (ch != ',') {
            return json_fail(parser, "prover output is not valid JSON");
        }
        parser->pos++;
        frame->expect_comma = false;
        frame->expect_key = frame->is_object;
        frame->expect_value = !frame->is_object;
        return true;
    }
    if (frame->is_object && frame->expect_key) {
        if (ch == '}' && frame->last_child == JSON_NONE) {
            parser->pos++;
            parser->depth--;
            *done = (parser->depth == 0U);
            return true;
        }
        if (!scan_string(parser, &frame->pending_key_off, &frame->pending_key_len)) {
            return false;
        }
        frame->expect_key = false;
        frame->expect_colon = true;
        return true;
    }
    if (frame->is_object && frame->expect_colon) {
        if (ch != ':') {
            return json_fail(parser, "prover output is not valid JSON");
        }
        parser->pos++;
        frame->expect_colon = false;
        frame->expect_value = true;
        return true;
    }
    if (frame->expect_value) {
        if (!frame->is_object && ch == ']' && frame->last_child == JSON_NONE) {
            parser->pos++;
            parser->depth--;
            *done = (parser->depth == 0U);
            return true;
        }
        return parse_value(parser);
    }
    return json_fail(parser, "prover output is not valid JSON");
}

bool json_parse(const char *text, size_t len, json_doc_t *doc)
{
    g_last_json_error = "prover output is not valid JSON";
    if (text == NULL || doc == NULL || len > UINT32_MAX) {
        return false;
    }
    json_parser_t *parser = &g_parser;
    memset(parser, 0, sizeof *parser);
    parser->text = text;
    parser->len = len;
    parser->nodes = g_node_pool;
    if (g_node_pool_cap > UINT32_MAX) {
        parser->cap = UINT32_MAX;
    } else {
        parser->cap = (uint32_t)g_node_pool_cap;
    }
    doc->text = NULL;
    doc->text_len = 0U;
    doc->node_count = 0U;
    doc->root = 0U;
    doc->nodes = NULL;
    skip_ws(parser);
    if (!parse_value(parser)) {
        g_last_json_error = parser->error != NULL ? parser->error : "prover output is not valid JSON";
        return false;
    }
    bool done = (parser->depth == 0U);
    while (!done) {
        skip_ws(parser);
        if (parser->pos >= parser->len) {
            (void)json_fail(parser, "prover output is truncated");
            break;
        }
        if (!step_frame(parser, &done)) {
            break;
        }
    }
    if (parser->error != NULL || !done) {
        g_last_json_error = parser->error != NULL ? parser->error : "prover output is not valid JSON";
        return false;
    }
    skip_ws(parser);
    if (parser->pos != parser->len) {
        g_last_json_error = "prover output is not valid JSON";
        return false;
    }
    doc->text = text;
    doc->text_len = len;
    doc->node_count = parser->count;
    doc->root = 0U;
    doc->nodes = g_node_pool;
    return true;
}

void json_free(json_doc_t *doc)
{
    if (doc != NULL) {
        doc->nodes = NULL;
        doc->node_count = 0U;
        doc->root = 0U;
        doc->text = NULL;
        doc->text_len = 0U;
    }
}

const json_node_t *json_get(const json_doc_t *doc, uint32_t id)
{
    if (doc == NULL || doc->nodes == NULL || id >= doc->node_count) {
        return NULL;
    }
    return &doc->nodes[id];
}

static bool hex_val(char ch, uint32_t *out)
{
    if (ch >= '0' && ch <= '9') {
        *out = (uint32_t)(ch - '0');
        return true;
    }
    if (ch >= 'a' && ch <= 'f') {
        *out = 10U + (uint32_t)(ch - 'a');
        return true;
    }
    if (ch >= 'A' && ch <= 'F') {
        *out = 10U + (uint32_t)(ch - 'A');
        return true;
    }
    return false;
}

size_t json_copy_string(const json_doc_t *doc, uint32_t off, uint32_t len, char *out, size_t cap)
{
    if (cap == 0U || doc == NULL || doc->text == NULL) {
        return 0U;
    }
    size_t written = 0U;
    uint32_t idx = 0U;
    while (idx < len && written + 1U < cap) {
        char ch = doc->text[off + idx];
        idx++;
        if (ch == '\\' && idx < len) {
            char esc = doc->text[off + idx++];
            if (esc == 'n') {
                ch = '\n';
            } else if (esc == 'r') {
                ch = '\r';
            } else if (esc == 't') {
                ch = '\t';
            } else if (esc == 'b') {
                ch = '\b';
            } else if (esc == 'f') {
                ch = '\f';
            } else if (esc == 'u' && idx + 4U <= len) {
                uint32_t code = 0U;
                for (uint32_t i = 0; i < 4U; i++) {
                    uint32_t digit = 0U;
                    (void)hex_val(doc->text[off + idx + i], &digit);
                    code = (code << 4U) | digit;
                }
                idx += 4U;
                ch = (code < 0x80U) ? (char)code : '?';
            } else {
                ch = esc;
            }
        }
        out[written++] = ch;
    }
    out[written] = '\0';
    return written;
}

static bool slice_next_char(const json_doc_t *doc, uint32_t off, uint32_t len, uint32_t *idx, char *out)
{
    if (*idx >= len) {
        return false;
    }
    char ch = doc->text[off + *idx];
    (*idx)++;
    if (ch == '\\' && *idx < len) {
        char esc = doc->text[off + *idx];
        (*idx)++;
        if (esc == 'n') {
            ch = '\n';
        } else if (esc == 'r') {
            ch = '\r';
        } else if (esc == 't') {
            ch = '\t';
        } else if (esc == 'b') {
            ch = '\b';
        } else if (esc == 'f') {
            ch = '\f';
        } else if (esc == 'u' && *idx + 4U <= len) {
            uint32_t code = 0U;
            for (uint32_t i = 0; i < 4U; i++) {
                uint32_t digit = 0U;
                (void)hex_val(doc->text[off + *idx + i], &digit);
                code = (code << 4U) | digit;
            }
            *idx += 4U;
            ch = (code < 0x80U) ? (char)code : '?';
        } else {
            ch = esc;
        }
    }
    *out = ch;
    return true;
}

static bool slice_equals(const json_doc_t *doc, uint32_t off, uint32_t len, const char *expected)
{
    size_t elen = strlen(expected);
    size_t ei = 0U;
    uint32_t idx = 0U;
    char ch = '\0';
    while (slice_next_char(doc, off, len, &idx, &ch)) {
        if (ei >= elen || ch != expected[ei]) {
            return false;
        }
        ei++;
    }
    return ei == elen;
}

static bool slice_starts_with(const json_doc_t *doc, uint32_t off, uint32_t len, const char *prefix)
{
    size_t plen = strlen(prefix);
    size_t pi = 0U;
    uint32_t idx = 0U;
    char ch = '\0';
    while (pi < plen) {
        if (!slice_next_char(doc, off, len, &idx, &ch) || ch != prefix[pi]) {
            return false;
        }
        pi++;
    }
    return true;
}

uint32_t json_obj_find(const json_doc_t *doc, uint32_t obj_id, const char *key)
{
    const json_node_t *obj = json_get(doc, obj_id);
    if (obj == NULL || obj->kind != JSON_OBJECT) {
        return JSON_NONE;
    }
    for (uint32_t child = obj->first_child; child != JSON_NONE; child = json_get(doc, child)->next_sibling) {
        const json_node_t *node = json_get(doc, child);
        if (node == NULL) {
            return JSON_NONE;
        }
        if (slice_equals(doc, node->key_off, node->key_len, key)) {
            return child;
        }
    }
    return JSON_NONE;
}

bool json_str_equals(const json_doc_t *doc, uint32_t str_id, const char *expected)
{
    const json_node_t *node = json_get(doc, str_id);
    if (node == NULL || node->kind != JSON_STRING) {
        return false;
    }
    return slice_equals(doc, node->val_off, node->val_len, expected);
}

bool json_str_starts_with(const json_doc_t *doc, uint32_t str_id, const char *prefix)
{
    const json_node_t *node = json_get(doc, str_id);
    if (node == NULL || node->kind != JSON_STRING) {
        return false;
    }
    return slice_starts_with(doc, node->val_off, node->val_len, prefix);
}

bool json_str_contains(const json_doc_t *doc, uint32_t str_id, const char *needle)
{
    const json_node_t *node = json_get(doc, str_id);
    if (node == NULL || node->kind != JSON_STRING) {
        return false;
    }
    char buf[PROMISE_PROP_MAX];
    (void)json_copy_string(doc, node->val_off, node->val_len, buf, sizeof buf);
    return strstr(buf, needle) != NULL;
}

bool json_key_equals(const json_doc_t *doc, uint32_t node_id, const char *expected)
{
    const json_node_t *node = json_get(doc, node_id);
    if (node == NULL) {
        return false;
    }
    return slice_equals(doc, node->key_off, node->key_len, expected);
}

bool json_key_starts_with(const json_doc_t *doc, uint32_t node_id, const char *prefix)
{
    const json_node_t *node = json_get(doc, node_id);
    if (node == NULL) {
        return false;
    }
    return slice_starts_with(doc, node->key_off, node->key_len, prefix);
}

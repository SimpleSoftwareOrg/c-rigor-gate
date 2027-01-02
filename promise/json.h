/* Iterative, strict JSON parser for CBMC `--json-ui` output. Nodes are allocated as the input grows. */
#ifndef PROMISE_JSON_H
#define PROMISE_JSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define JSON_NONE UINT32_MAX

typedef enum {
    JSON_NULL = 0,
    JSON_BOOL,
    JSON_NUMBER,
    JSON_STRING,
    JSON_ARRAY,
    JSON_OBJECT
} json_kind_t;

typedef struct {
    json_kind_t kind;
    uint32_t key_off;
    uint32_t key_len;
    uint32_t val_off;
    uint32_t val_len;
    uint32_t first_child;
    uint32_t next_sibling;
} json_node_t;

typedef struct {
    const char *text;
    size_t text_len;
    uint32_t node_count;
    uint32_t root;
    json_node_t *nodes;
} json_doc_t;

/* Parses `text[0..len]` strictly into `doc`. Returns false on any syntax, nesting or capacity error. */
bool json_parse(const char *text, size_t len, json_doc_t *doc);

/* Why the last parse failed. */
const char *json_last_error(void);

void json_free(json_doc_t *doc);

/* Accessors over a successfully parsed document. */
const json_node_t *json_get(const json_doc_t *doc, uint32_t id);
uint32_t json_obj_find(const json_doc_t *doc, uint32_t obj_id, const char *key);
bool json_str_equals(const json_doc_t *doc, uint32_t str_id, const char *expected);
bool json_str_starts_with(const json_doc_t *doc, uint32_t str_id, const char *prefix);
bool json_str_contains(const json_doc_t *doc, uint32_t str_id, const char *needle);
bool json_key_equals(const json_doc_t *doc, uint32_t node_id, const char *expected);
bool json_key_starts_with(const json_doc_t *doc, uint32_t node_id, const char *prefix);
size_t json_copy_string(const json_doc_t *doc, uint32_t off, uint32_t len, char *out, size_t cap);

#endif

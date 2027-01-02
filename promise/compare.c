/* Compares OLD.i and NEW.i promises for implication weakening within the OLD unwind bound.
 *
 * For each promise f in both files (when new_unwind >= old_unwind):
 *   1. Verifies struct f_given and struct f_got match in member names, canonical types, and order.
 *   2. Verifies f_requires and f_ensures on both sides do not change static-lifetime data.
 *   3. Checks A: for every given, old_requires(given) implies new_requires(given).
 *   4. Checks B: for every given meeting old_requires and every free got,
 *                new_ensures(given, got) implies old_ensures(given, got).
 *   5. Checks that the text of f_run and f_draw is the same (compare_texts.h). */
#define _GNU_SOURCE
#include "compare.h"
#include "compare_texts.h"
#include "guard.h"
#include "json.h"
#include "rename.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SIG_BUF_MAX 4096U
#define SIG_STACK_MAX 64U
#define GOTO_FN_MAX 4096U
#define GOTO_NODE_STACK_MAX 4096U

typedef struct {
    char given_sig[SIG_BUF_MAX];
    char got_sig[SIG_BUF_MAX];
    bool has_given;
    bool has_got;
} promise_schema_t;

typedef struct {
    char file_statics[PROMISE_STATIC_VARS_MAX][PROMISE_NAME_MAX];
    uint32_t file_static_count;
    char local_statics[PROMISE_STATIC_VARS_MAX][PROMISE_PROP_MAX];
    uint32_t local_static_count;
    promise_schema_t schemas[PROMISE_MAX_PROMISES];
} file_info_t;

typedef struct {
    char name[PROMISE_NAME_MAX];
    bool in_old;
    bool in_new;
    uint32_t old_idx;
    uint32_t new_idx;
} merged_item_t;

typedef struct {
    char text[SIG_BUF_MAX];
    size_t len;
    bool overflow;
} sig_buf_t;

/* A side as it is written: the guards judge these words, the prover gets a changed text. */
typedef struct {
    const char *text;
    size_t length;
} promise_source_text_t;

static char g_combined_buf[PROMISE_COMBINED_LIMIT_BYTES];
static char g_side_text[2][PROMISE_INPUT_LIMIT_BYTES];
static compare_digests_t g_digests[2][PROMISE_MAX_PROMISES];
static char g_old_names[PROMISE_MAX_PROMISES][PROMISE_NAME_MAX];
static char g_new_names[PROMISE_MAX_PROMISES][PROMISE_NAME_MAX];
static file_info_t g_old_info;
static file_info_t g_new_info;
static merged_item_t g_merged[PROMISE_MAX_PROMISES];
static bool g_local_dirty_old_req[PROMISE_MAX_PROMISES];
static bool g_local_dirty_old_ens[PROMISE_MAX_PROMISES];
static bool g_local_dirty_new_req[PROMISE_MAX_PROMISES];
static bool g_local_dirty_new_ens[PROMISE_MAX_PROMISES];
static char g_fn_names[GOTO_FN_MAX][PROMISE_NAME_MAX];
static bool g_fn_visited[GOTO_FN_MAX];
static uint32_t g_fn_node[GOTO_FN_MAX];
static uint32_t g_fn_queue[GOTO_FN_MAX];
static uint32_t g_scan_nodes[GOTO_NODE_STACK_MAX];
static bool g_scan_addr[GOTO_NODE_STACK_MAX];
static bool g_scan_full;

const char *compare_verdict_name(compare_verdict_t verdict) {
    static const char *const names[] = {"kept", "new", "undecided", "removed", "weakened"};
    return names[verdict];
}

static int verdict_rank(compare_verdict_t verdict) {
    switch (verdict) {
        case CMP_WEAKENED:
            return 4;
        case CMP_REMOVED:
            return 3;
        case CMP_UNDECIDED:
            return 2;
        case CMP_NEW:
            return 1;
        case CMP_KEPT:
            return 0;
    }
    return 0;
}

compare_verdict_t compare_overall_verdict(const compare_entry_t *entries, uint32_t count) {
    compare_verdict_t worst = CMP_KEPT;
    for (uint32_t i = 0U; i < count; i++) {
        if (verdict_rank(entries[i].verdict) > verdict_rank(worst)) {
            worst = entries[i].verdict;
        }
    }
    return worst;
}

static void sig_append(sig_buf_t *buf, const char *str) {
    size_t slen = strlen(str);
    if (buf->overflow || slen >= sizeof buf->text - buf->len) {
        buf->overflow = true;
        return;
    }
    memcpy(buf->text + buf->len, str, slen);
    buf->len += slen;
    buf->text[buf->len] = '\0';
}

static void sig_append_node_str(sig_buf_t *buf, const json_doc_t *doc, uint32_t node_id) {
    char tmp[PROMISE_PROP_MAX];
    const json_node_t *node = json_get(doc, node_id);
    if (node == NULL || node->kind != JSON_STRING) {
        return;
    }
    (void)json_copy_string(doc, node->val_off, node->val_len, tmp, sizeof tmp);
    sig_append(buf, tmp);
}

static uint32_t find_id_node(const json_doc_t *doc, uint32_t named_sub, const char *key) {
    uint32_t entry = json_obj_find(doc, named_sub, key);
    if (entry == JSON_NONE) {
        return JSON_NONE;
    }
    return json_obj_find(doc, entry, "id");
}

static bool named_sub_is(const json_doc_t *doc, uint32_t named_sub, const char *key, const char *expected) {
    uint32_t id = find_id_node(doc, named_sub, key);
    return id != JSON_NONE && json_str_equals(doc, id, expected);
}

static uint32_t get_sub_elem(const json_doc_t *doc, uint32_t obj_id, uint32_t index) {
    uint32_t sub_id = json_obj_find(doc, obj_id, "sub");
    const json_node_t *sub = json_get(doc, sub_id);
    if (sub == NULL || sub->kind != JSON_ARRAY) {
        return JSON_NONE;
    }
    uint32_t cur = 0U;
    for (uint32_t elem = sub->first_child; elem != JSON_NONE; elem = json_get(doc, elem)->next_sibling) {
        if (cur == index) {
            return elem;
        }
        cur++;
    }
    return JSON_NONE;
}

static bool format_type_sig_safe(const json_doc_t *doc, uint32_t symtab_id, uint32_t type_id, char visited[][PROMISE_NAME_MAX],
                                 uint32_t visit_count, uint32_t depth, sig_buf_t *out) {
    if (depth > 24U || out->overflow) {
        out->overflow = true;
        return false;
    }
    uint32_t id_node = json_obj_find(doc, type_id, "id");
    uint32_t ns = json_obj_find(doc, type_id, "namedSub");
    if (id_node == JSON_NONE) {
        sig_append(out, "?");
        return !out->overflow;
    }
    if (json_str_equals(doc, id_node, "struct_tag") || json_str_equals(doc, id_node, "union_tag") ||
        json_str_equals(doc, id_node, "c_enum_tag") || json_str_equals(doc, id_node, "symbol")) {
        uint32_t ident_node = find_id_node(doc, ns, "identifier");
        char sym_name[PROMISE_NAME_MAX];
        const json_node_t *in = json_get(doc, ident_node);
        if (in == NULL || in->kind != JSON_STRING) {
            sig_append(out, "tag(?)");
            return !out->overflow;
        }
        (void)json_copy_string(doc, in->val_off, in->val_len, sym_name, sizeof sym_name);
        if (named_sub_is(doc, ns, "#constant", "1")) {
            sig_append(out, "const:");
        }
        if (named_sub_is(doc, ns, "#volatile", "1")) {
            sig_append(out, "vol:");
        }
        for (uint32_t k = 0U; k < visit_count; k++) {
            if (strcmp(visited[k], sym_name) == 0) {
                char rec[32];
                (void)snprintf(rec, sizeof rec, "rec(%u)", k);
                sig_append(out, rec);
                return !out->overflow;
            }
        }
        uint32_t sym_entry = json_obj_find(doc, symtab_id, sym_name);
        uint32_t sym_type = json_obj_find(doc, sym_entry, "type");
        if (sym_type == JSON_NONE) {
            sig_append(out, "ext(");
            sig_append(out, sym_name);
            sig_append(out, ")");
            return !out->overflow;
        }
        if (visit_count >= 16U) {
            out->overflow = true;
            return false;
        }
        (void)snprintf(visited[visit_count], PROMISE_NAME_MAX, "%s", sym_name);
        return format_type_sig_safe(doc, symtab_id, sym_type, visited, visit_count + 1U, depth + 1U, out);
    }
    if (named_sub_is(doc, ns, "#constant", "1")) {
        sig_append(out, "const:");
    }
    if (named_sub_is(doc, ns, "#volatile", "1")) {
        sig_append(out, "vol:");
    }
    if (json_str_equals(doc, id_node, "unsignedbv") || json_str_equals(doc, id_node, "signedbv") ||
        json_str_equals(doc, id_node, "floatbv") || json_str_equals(doc, id_node, "c_bool")) {
        sig_append_node_str(out, doc, id_node);
        uint32_t w = find_id_node(doc, ns, "width");
        if (w != JSON_NONE) {
            sig_append(out, ":");
            sig_append_node_str(out, doc, w);
        }
        uint32_t ct = find_id_node(doc, ns, "#c_type");
        if (ct != JSON_NONE) {
            sig_append(out, ":");
            sig_append_node_str(out, doc, ct);
        }
        return !out->overflow;
    }
    if (json_str_equals(doc, id_node, "c_bit_field")) {
        sig_append(out, "bf:");
        sig_append_node_str(out, doc, find_id_node(doc, ns, "width"));
        sig_append(out, "(");
        if (!format_type_sig_safe(doc, symtab_id, get_sub_elem(doc, type_id, 0U), visited, visit_count, depth + 1U,
                                  out)) {
            return false;
        }
        sig_append(out, ")");
        return !out->overflow;
    }
    if (json_str_equals(doc, id_node, "pointer")) {
        sig_append(out, "ptr:");
        sig_append_node_str(out, doc, find_id_node(doc, ns, "width"));
        sig_append(out, "(");
        if (!format_type_sig_safe(doc, symtab_id, get_sub_elem(doc, type_id, 0U), visited, visit_count, depth + 1U,
                                  out)) {
            return false;
        }
        sig_append(out, ")");
        return !out->overflow;
    }
    if (json_str_equals(doc, id_node, "array")) {
        uint32_t size_entry = json_obj_find(doc, ns, "size");
        uint32_t size_ns = json_obj_find(doc, size_entry, "namedSub");
        sig_append(out, "arr[");
        sig_append_node_str(out, doc, find_id_node(doc, size_ns, "value"));
        sig_append(out, "](");
        if (!format_type_sig_safe(doc, symtab_id, get_sub_elem(doc, type_id, 0U), visited, visit_count, depth + 1U,
                                  out)) {
            return false;
        }
        sig_append(out, ")");
        return !out->overflow;
    }
    if (json_str_equals(doc, id_node, "struct") || json_str_equals(doc, id_node, "union")) {
        sig_append_node_str(out, doc, id_node);
        sig_append(out, "{");
        uint32_t comps_entry = json_obj_find(doc, ns, "components");
        uint32_t comps_sub = json_obj_find(doc, comps_entry, "sub");
        const json_node_t *carr = json_get(doc, comps_sub);
        if (carr != NULL && carr->kind == JSON_ARRAY) {
            bool first = true;
            for (uint32_t comp = carr->first_child; comp != JSON_NONE; comp = json_get(doc, comp)->next_sibling) {
                uint32_t cns = json_obj_find(doc, comp, "namedSub");
                if (named_sub_is(doc, cns, "#is_padding", "1")) {
                    continue;
                }
                uint32_t cname_id = find_id_node(doc, cns, "name");
                if (cname_id != JSON_NONE && json_str_starts_with(doc, cname_id, "$pad")) {
                    continue;
                }
                if (!first) {
                    sig_append(out, ",");
                }
                first = false;
                sig_append_node_str(out, doc, cname_id);
                sig_append(out, ":");
                uint32_t ctype = json_obj_find(doc, cns, "type");
                if (!format_type_sig_safe(doc, symtab_id, ctype, visited, visit_count, depth + 1U, out)) {
                    return false;
                }
            }
        }
        sig_append(out, "}");
        return !out->overflow;
    }
    if (json_str_equals(doc, id_node, "c_enum")) {
        sig_append(out, "enum(");
        if (!format_type_sig_safe(doc, symtab_id, get_sub_elem(doc, type_id, 0U), visited, visit_count, depth + 1U,
                                  out)) {
            return false;
        }
        sig_append(out, "){");
        uint32_t body_entry = json_obj_find(doc, ns, "body");
        uint32_t body_sub = json_obj_find(doc, body_entry, "sub");
        const json_node_t *barr = json_get(doc, body_sub);
        if (barr != NULL && barr->kind == JSON_ARRAY) {
            bool first = true;
            for (uint32_t elem = barr->first_child; elem != JSON_NONE; elem = json_get(doc, elem)->next_sibling) {
                uint32_t ens = json_obj_find(doc, elem, "namedSub");
                if (!first) {
                    sig_append(out, ",");
                }
                first = false;
                sig_append_node_str(out, doc, find_id_node(doc, ens, "base_name"));
                sig_append(out, "=");
                sig_append_node_str(out, doc, find_id_node(doc, ens, "value"));
            }
        }
        sig_append(out, "}");
        return !out->overflow;
    }
    sig_append_node_str(out, doc, id_node);
    return !out->overflow;
}

static bool compute_type_sig(const json_doc_t *doc, uint32_t symtab_id, uint32_t type_id, char out_buf[SIG_BUF_MAX]) {
    sig_buf_t buf;
    memset(&buf, 0, sizeof buf);
    char visited[16][PROMISE_NAME_MAX];
    if (!format_type_sig_safe(doc, symtab_id, type_id, visited, 0U, 0U, &buf)) {
        return false;
    }
    memcpy(out_buf, buf.text, buf.len + 1U);
    return true;
}

static bool is_const_static_type(const json_doc_t *doc, uint32_t type_id) {
    uint32_t cur = type_id;
    for (uint32_t step = 0U; step < 16U && cur != JSON_NONE; step++) {
        uint32_t ns = json_obj_find(doc, cur, "namedSub");
        if (named_sub_is(doc, ns, "#constant", "1")) {
            return true;
        }
        uint32_t id_node = json_obj_find(doc, cur, "id");
        if (id_node != JSON_NONE && json_str_equals(doc, id_node, "array")) {
            cur = get_sub_elem(doc, cur, 0U);
            continue;
        }
        return false;
    }
    return false;
}

static bool json_bool_is_true(const json_doc_t *doc, uint32_t id) {
    const json_node_t *node = json_get(doc, id);
    if (node == NULL || node->kind != JSON_BOOL) {
        return false;
    }
    return node->val_len == 4U && memcmp(doc->text + node->val_off, "true", 4U) == 0;
}

static uint32_t find_top_field(const json_doc_t *doc, const char *key) {
    const json_node_t *root = json_get(doc, doc->root);
    if (root == NULL || root->kind != JSON_ARRAY) {
        return JSON_NONE;
    }
    for (uint32_t elem = root->first_child; elem != JSON_NONE; elem = json_get(doc, elem)->next_sibling) {
        uint32_t msg_type = json_obj_find(doc, elem, "messageType");
        if (msg_type != JSON_NONE && json_str_equals(doc, msg_type, "ERROR")) {
            return JSON_NONE;
        }
        uint32_t found = json_obj_find(doc, elem, key);
        if (found != JSON_NONE) {
            return found;
        }
    }
    return JSON_NONE;
}

static bool load_file_info(const compare_opts_t *opts, const char *path, char names[][PROMISE_NAME_MAX],
                           uint32_t name_count, file_info_t *info, const char **error, char *err_out, size_t err_cap) {
    memset(info, 0, sizeof *info);
    char *argv[10];
    int argc = 0;
    argv[argc++] = (char *)opts->cbmc_path;
    argv[argc++] = (char *)"--c17";
    argv[argc++] = (char *)"--arch";
    argv[argc++] = (char *)opts->arch;
    argv[argc++] = (char *)"--no-self-loops-to-assumptions";
    argv[argc++] = (char *)"--show-symbol-table";
    argv[argc++] = (char *)"--json-ui";
    argv[argc++] = (char *)path;
    argv[argc] = NULL;

    int exit_code = -1;
    size_t out_len = 0U;
    promise_call_status_t st = promise_cbmc_run_args(opts->cbmc_path, argv, opts->cbmc_env, &exit_code, &out_len, true,
                                                     error, err_out, err_cap);
    if (st != PROMISE_CALL_OK) {
        return false;
    }
    if (exit_code != 0) {
        *error = "prover failed to inspect promise file";
        return false;
    }
    json_doc_t doc;
    if (!json_parse(promise_stdout_buf(), out_len, &doc)) {
        *error = "prover symbol table is not valid JSON";
        return false;
    }
    if (!promise_cbmc_check_messages(&doc, error)) {
        return false;
    }
    uint32_t symtab_id = find_top_field(&doc, "symbolTable");
    const json_node_t *symtab = json_get(&doc, symtab_id);
    if (symtab == NULL || symtab->kind != JSON_OBJECT) {
        *error = "prover output missing symbolTable";
        return false;
    }
    for (uint32_t i = 0U; i < name_count; i++) {
        char tag_name[PROMISE_PROP_MAX];
        (void)snprintf(tag_name, sizeof tag_name, "tag-%s_given", names[i]);
        uint32_t g_entry = json_obj_find(&doc, symtab_id, tag_name);
        uint32_t g_type = json_obj_find(&doc, g_entry, "type");
        if (g_type != JSON_NONE) {
            info->schemas[i].has_given = compute_type_sig(&doc, symtab_id, g_type, info->schemas[i].given_sig);
        }
        (void)snprintf(tag_name, sizeof tag_name, "tag-%s_got", names[i]);
        uint32_t r_entry = json_obj_find(&doc, symtab_id, tag_name);
        uint32_t r_type = json_obj_find(&doc, r_entry, "type");
        if (r_type != JSON_NONE) {
            info->schemas[i].has_got = compute_type_sig(&doc, symtab_id, r_type, info->schemas[i].got_sig);
        }
    }
    for (uint32_t entry = symtab->first_child; entry != JSON_NONE; entry = json_get(&doc, entry)->next_sibling) {
        if (!json_bool_is_true(&doc, json_obj_find(&doc, entry, "isStaticLifetime"))) {
            continue;
        }
        if (json_bool_is_true(&doc, json_obj_find(&doc, entry, "isType")) ||
            json_bool_is_true(&doc, json_obj_find(&doc, entry, "isMacro")) ||
            json_bool_is_true(&doc, json_obj_find(&doc, entry, "isExtern")) ||
            json_bool_is_true(&doc, json_obj_find(&doc, entry, "isAuxiliary"))) {
            continue;
        }
        char key[PROMISE_PROP_MAX];
        (void)json_copy_string(&doc, json_get(&doc, entry)->key_off, json_get(&doc, entry)->key_len, key, sizeof key);
        if (strncmp(key, "__CPROVER_", 10U) == 0 || strchr(key, '$') != NULL) {
            continue;
        }
        uint32_t type_id = json_obj_find(&doc, entry, "type");
        uint32_t tid = json_obj_find(&doc, type_id, "id");
        if (tid != JSON_NONE && json_str_equals(&doc, tid, "code")) {
            continue;
        }
        if (is_const_static_type(&doc, type_id)) {
            continue;
        }
        if (strstr(key, "::") == NULL) {
            if (info->file_static_count >= PROMISE_STATIC_VARS_MAX) {
                *error = "too many mutable static variables";
                return false;
            }
            (void)snprintf(info->file_statics[info->file_static_count++], PROMISE_NAME_MAX, "%s", key);
        } else {
            if (info->local_static_count >= PROMISE_STATIC_VARS_MAX) {
                *error = "too many function-local mutable static variables";
                return false;
            }
            (void)snprintf(info->local_statics[info->local_static_count++], PROMISE_PROP_MAX, "%s", key);
        }
    }
    return true;
}

static bool is_local_static_name(const file_info_t *info, const char *name) {
    for (uint32_t i = 0U; i < info->local_static_count; i++) {
        if (strcmp(info->local_statics[i], name) == 0) {
            return true;
        }
    }
    return false;
}

static bool expr_mentions_local_static(const json_doc_t *doc, uint32_t root_id, const file_info_t *info,
                                       bool only_address_of) {
    uint32_t *stack = g_scan_nodes;
    bool *in_addr = g_scan_addr;
    uint32_t top = 0U;
    if (root_id == JSON_NONE) {
        return false;
    }
    stack[top] = root_id;
    in_addr[top] = false;
    top++;
    while (top > 0U) {
        top--;
        uint32_t nid = stack[top];
        bool addr_ctx = in_addr[top];
        const json_node_t *node = json_get(doc, nid);
        if (node == NULL) {
            continue;
        }
        if (node->kind == JSON_OBJECT) {
            uint32_t id_node = json_obj_find(doc, nid, "id");
            bool next_addr = addr_ctx || (id_node != JSON_NONE && json_str_equals(doc, id_node, "address_of"));
            if (id_node != JSON_NONE && json_str_equals(doc, id_node, "symbol") && (!only_address_of || addr_ctx)) {
                uint32_t ns = json_obj_find(doc, nid, "namedSub");
                uint32_t sym_id = find_id_node(doc, ns, "identifier");
                const json_node_t *sn = json_get(doc, sym_id);
                if (sn != NULL && sn->kind == JSON_STRING) {
                    char sym_name[PROMISE_PROP_MAX];
                    (void)json_copy_string(doc, sn->val_off, sn->val_len, sym_name, sizeof sym_name);
                    if (is_local_static_name(info, sym_name)) {
                        return true;
                    }
                }
            }
            for (uint32_t ch = node->first_child; ch != JSON_NONE; ch = json_get(doc, ch)->next_sibling) {
                if (top >= GOTO_NODE_STACK_MAX) {
                    g_scan_full = true;
                    return true;
                }
                stack[top] = ch;
                in_addr[top] = next_addr;
                top++;
            }
        } else if (node->kind == JSON_ARRAY) {
            for (uint32_t ch = node->first_child; ch != JSON_NONE; ch = json_get(doc, ch)->next_sibling) {
                if (top >= GOTO_NODE_STACK_MAX) {
                    g_scan_full = true;
                    return true;
                }
                stack[top] = ch;
                in_addr[top] = addr_ctx;
                top++;
            }
        }
    }
    return false;
}

static bool fn_writes_local_static(const json_doc_t *doc, uint32_t fn_count, const char *start_fn,
                                   const file_info_t *info) {
    memset(g_fn_visited, 0, fn_count * sizeof(bool));
    uint32_t *queue = g_fn_queue;
    uint32_t qhead = 0U;
    uint32_t qtail = 0U;
    for (uint32_t i = 0U; i < fn_count; i++) {
        if (strcmp(g_fn_names[i], start_fn) == 0) {
            g_fn_visited[i] = true;
            queue[qtail++] = i;
            break;
        }
    }
    while (qhead < qtail) {
        uint32_t fi = queue[qhead++];
        uint32_t instrs_id = json_obj_find(doc, g_fn_node[fi], "instructions");
        const json_node_t *instrs = json_get(doc, instrs_id);
        if (instrs == NULL || instrs->kind != JSON_ARRAY) {
            continue;
        }
        for (uint32_t ins = instrs->first_child; ins != JSON_NONE; ins = json_get(doc, ins)->next_sibling) {
            uint32_t iid = json_obj_find(doc, ins, "instructionId");
            uint32_t code = json_obj_find(doc, ins, "code");
            if (iid != JSON_NONE && json_str_equals(doc, iid, "ASSIGN")) {
                uint32_t lhs = get_sub_elem(doc, code, 0U);
                if (expr_mentions_local_static(doc, lhs, info, false)) {
                    return true;
                }
            }
            if (expr_mentions_local_static(doc, ins, info, true)) {
                return true;
            }
            if (iid != JSON_NONE && json_str_equals(doc, iid, "FUNCTION_CALL")) {
                uint32_t callee = get_sub_elem(doc, code, 1U);
                uint32_t cns = json_obj_find(doc, callee, "namedSub");
                uint32_t cid = find_id_node(doc, cns, "identifier");
                const json_node_t *cn = json_get(doc, cid);
                if (cn != NULL && cn->kind == JSON_STRING) {
                    char cname[PROMISE_NAME_MAX];
                    (void)json_copy_string(doc, cn->val_off, cn->val_len, cname, sizeof cname);
                    for (uint32_t k = 0U; k < fn_count; k++) {
                        if (!g_fn_visited[k] && strcmp(g_fn_names[k], cname) == 0) {
                            g_fn_visited[k] = true;
                            queue[qtail++] = k;
                        }
                    }
                }
            }
        }
    }
    return false;
}

static bool scan_local_static_writes(const compare_opts_t *opts, const char *path,
                                     char names[][PROMISE_NAME_MAX], uint32_t name_count, const file_info_t *info,
                                     bool *dirty_req, bool *dirty_ens, const char **error, char *err_out,
                                     size_t err_cap) {
    memset(dirty_req, 0, name_count * sizeof(bool));
    memset(dirty_ens, 0, name_count * sizeof(bool));
    if (info->local_static_count == 0U) {
        return true;
    }
    char *argv[10];
    int argc = 0;
    argv[argc++] = (char *)opts->cbmc_path;
    argv[argc++] = (char *)"--c17";
    argv[argc++] = (char *)"--arch";
    argv[argc++] = (char *)opts->arch;
    argv[argc++] = (char *)"--no-self-loops-to-assumptions";
    argv[argc++] = (char *)"--show-goto-functions";
    argv[argc++] = (char *)"--json-ui";
    argv[argc++] = (char *)path;
    argv[argc] = NULL;

    int exit_code = -1;
    size_t out_len = 0U;
    promise_call_status_t st = promise_cbmc_run_args(opts->cbmc_path, argv, opts->cbmc_env, &exit_code, &out_len, true,
                                                     error, err_out, err_cap);
    if (st != PROMISE_CALL_OK) {
        return false;
    }
    if (exit_code != 0) {
        *error = "prover failed to inspect goto functions";
        return false;
    }
    json_doc_t doc;
    if (!json_parse(promise_stdout_buf(), out_len, &doc)) {
        *error = "prover goto functions output is not valid JSON";
        return false;
    }
    if (!promise_cbmc_check_messages(&doc, error)) {
        return false;
    }
    uint32_t fns_id = find_top_field(&doc, "functions");
    const json_node_t *fns = json_get(&doc, fns_id);
    if (fns == NULL || fns->kind != JSON_ARRAY) {
        *error = "prover output missing functions array";
        return false;
    }
    uint32_t fn_count = 0U;
    for (uint32_t fn = fns->first_child; fn != JSON_NONE; fn = json_get(&doc, fn)->next_sibling) {
        uint32_t fname_id = json_obj_find(&doc, fn, "name");
        const json_node_t *fnn = json_get(&doc, fname_id);
        if (fnn == NULL || fnn->kind != JSON_STRING) {
            continue;
        }
        if (fn_count >= GOTO_FN_MAX) {
            *error = "too many functions in the text of a promise for the check of its static data";
            return false;
        }
        (void)json_copy_string(&doc, fnn->val_off, fnn->val_len, g_fn_names[fn_count], PROMISE_NAME_MAX);
        g_fn_node[fn_count] = fn;
        fn_count++;
    }
    for (uint32_t i = 0U; i < name_count; i++) {
        char target[PROMISE_PROP_MAX];
        (void)snprintf(target, sizeof target, "%s_requires", names[i]);
        dirty_req[i] = fn_writes_local_static(&doc, fn_count, target, info);
        (void)snprintf(target, sizeof target, "%s_ensures", names[i]);
        dirty_ens[i] = fn_writes_local_static(&doc, fn_count, target, info);
    }
    if (g_scan_full) {
        *error = "an expression of a promise has too many parts for the check of its static data";
        return false;
    }
    return true;
}

static bool merge_promises(uint32_t old_count, uint32_t new_count, const char *only_fn, uint32_t *out_count,
                           const char **error) {
    uint32_t oi = 0U;
    uint32_t ni = 0U;
    uint32_t mc = 0U;
    while (oi < old_count || ni < new_count) {
        int cmp = 0;
        if (oi >= old_count) {
            cmp = 1;
        } else if (ni >= new_count) {
            cmp = -1;
        } else {
            cmp = strcmp(g_old_names[oi], g_new_names[ni]);
        }
        const char *name = (cmp <= 0) ? g_old_names[oi] : g_new_names[ni];
        if (only_fn == NULL || strcmp(name, only_fn) == 0) {
            if (mc >= PROMISE_MAX_PROMISES) {
                *error = "too many promises across old and new files";
                return false;
            }
            merged_item_t *item = &g_merged[mc++];
            memset(item, 0, sizeof *item);
            (void)snprintf(item->name, sizeof item->name, "%s", name);
            if (cmp == 0) {
                item->in_old = true;
                item->in_new = true;
                item->old_idx = oi;
                item->new_idx = ni;
            } else if (cmp < 0) {
                item->in_old = true;
                item->old_idx = oi;
            } else {
                item->in_new = true;
                item->new_idx = ni;
            }
        }
        if (cmp <= 0) {
            oi++;
        }
        if (cmp >= 0) {
            ni++;
        }
    }
    if (mc == 0U) {
        *error = (only_fn != NULL) ? "requested promise not found in either file" : "no promises found in either file";
        return false;
    }
    *out_count = mc;
    return true;
}

static bool emit_snapshot_save(promise_outbuf_t *out, const char *prefix, const file_info_t *info) {
    for (uint32_t i = 0U; i < info->file_static_count; i++) {
        if (!promise_outbuf_printf(out, "    unsigned char _cg_snap_%u[sizeof(%s%s)];\n", i, prefix,
                                   info->file_statics[i]) ||
            !promise_outbuf_printf(out, "    unsigned char _cg_post_%u[sizeof(%s%s)];\n", i, prefix,
                                   info->file_statics[i]) ||
            !promise_outbuf_printf(out, "    memcpy(_cg_snap_%u, &%s%s, sizeof(%s%s));\n", i, prefix,
                                   info->file_statics[i], prefix, info->file_statics[i])) {
            return false;
        }
    }
    return true;
}

static bool emit_snapshot_check(promise_outbuf_t *out, const char *prefix, const file_info_t *info) {
    for (uint32_t i = 0U; i < info->file_static_count; i++) {
        if (!promise_outbuf_printf(out, "    memcpy(_cg_post_%u, &%s%s, sizeof(%s%s));\n", i, prefix,
                                   info->file_statics[i], prefix, info->file_statics[i]) ||
            !promise_outbuf_printf(
                out, "    __CPROVER_assert(__CPROVER_array_equal(_cg_post_%u, _cg_snap_%u), \"static %s unchanged\");\n",
                i, i, info->file_statics[i])) {
            return false;
        }
    }
    return true;
}

static bool emit_reverse_harness(promise_outbuf_t *out, const char *f) {
    if (!promise_outbuf_printf(out, "void ctest_cmp_ra_%s(void) {\n", f) ||
        !promise_outbuf_printf(out, "    struct _cg_old_%s_given given;\n", f) ||
        !promise_outbuf_printf(out, "    struct _cg_new_%s_given new_given;\n", f) ||
        !promise_outbuf_puts(out, "    memcpy(&new_given, &given, sizeof given);\n") ||
        !promise_outbuf_printf(out, "    _Bool _new_req = _cg_new_%s_requires(&new_given);\n", f) ||
        !promise_outbuf_puts(out, "    __CPROVER_assume(_new_req);\n") ||
        !promise_outbuf_printf(out, "    _Bool _old_req = _cg_old_%s_requires(&given);\n", f) ||
        !promise_outbuf_puts(out, "    __CPROVER_assert(_old_req, \"A: new requires implies old requires\");\n") ||
        !promise_outbuf_puts(out, "}\n")) {
        return false;
    }
    if (!promise_outbuf_printf(out, "void ctest_cmp_rb_%s(void) {\n", f) ||
        !promise_outbuf_printf(out, "    struct _cg_old_%s_given given;\n", f) ||
        !promise_outbuf_printf(out, "    struct _cg_new_%s_given new_given;\n", f) ||
        !promise_outbuf_printf(out, "    struct _cg_old_%s_got got;\n", f) ||
        !promise_outbuf_printf(out, "    struct _cg_new_%s_got new_got;\n", f) ||
        !promise_outbuf_puts(out, "    memcpy(&new_given, &given, sizeof given);\n") ||
        !promise_outbuf_puts(out, "    memcpy(&new_got, &got, sizeof got);\n") ||
        !promise_outbuf_printf(out, "    _Bool _new_req = _cg_new_%s_requires(&new_given);\n", f) ||
        !promise_outbuf_puts(out, "    __CPROVER_assume(_new_req);\n") ||
        !promise_outbuf_printf(out, "    _Bool _old_ens = _cg_old_%s_ensures(&given, &got);\n", f) ||
        !promise_outbuf_printf(out, "    _Bool _new_ens = _cg_new_%s_ensures(&new_given, &new_got);\n", f) ||
        !promise_outbuf_puts(out, "    __CPROVER_assert(!_old_ens || _new_ens, \"B: old ensures implies new ensures\");\n") ||
        !promise_outbuf_puts(out, "}\n")) {
        return false;
    }
    return true;
}

static bool emit_harness(promise_outbuf_t *out, const merged_item_t *items, uint32_t count, bool has_memcpy,
                         const compare_opts_t *opts) {
    if (!promise_outbuf_printf(out, "\n# 1 \"%s\"\n", PROMISE_HARNESS_FILE)) {
        return false;
    }
    if (!has_memcpy && !promise_outbuf_puts(out, "extern void *memcpy(void *, const void *, __CPROVER_size_t);\n")) {
        return false;
    }
    if (opts->new_unwind < opts->old_unwind) {
        return true;
    }
    for (uint32_t i = 0U; i < count; i++) {
        const merged_item_t *it = &items[i];
        if (!it->in_old || !it->in_new) {
            continue;
        }
        const promise_schema_t *os = &g_old_info.schemas[it->old_idx];
        const promise_schema_t *ns = &g_new_info.schemas[it->new_idx];
        if (!os->has_given || !ns->has_given || !os->has_got || !ns->has_got) {
            continue;
        }
        if (strcmp(os->given_sig, ns->given_sig) != 0 || strcmp(os->got_sig, ns->got_sig) != 0) {
            continue;
        }
        const char *f = it->name;
        if (g_old_info.file_static_count > 0U) {
            if (!promise_outbuf_printf(out, "void ctest_cmp_pure_old_req_%s(void) {\n", f) ||
                !promise_outbuf_printf(out, "    struct _cg_old_%s_given given;\n", f) ||
                !emit_snapshot_save(out, "_cg_old_", &g_old_info) ||
                !promise_outbuf_printf(out, "    (void)_cg_old_%s_requires(&given);\n", f) ||
                !emit_snapshot_check(out, "_cg_old_", &g_old_info) ||
                !promise_outbuf_puts(out, "}\n")) {
                return false;
            }
            if (!promise_outbuf_printf(out, "void ctest_cmp_pure_old_ens_%s(void) {\n", f) ||
                !promise_outbuf_printf(out, "    struct _cg_old_%s_given given;\n", f) ||
                !promise_outbuf_printf(out, "    struct _cg_old_%s_got got;\n", f) ||
                !promise_outbuf_printf(out, "    _Bool _cg_req = _cg_old_%s_requires(&given);\n", f) ||
                !promise_outbuf_puts(out, "    __CPROVER_assume(_cg_req);\n") ||
                !emit_snapshot_save(out, "_cg_old_", &g_old_info) ||
                !promise_outbuf_printf(out, "    (void)_cg_old_%s_ensures(&given, &got);\n", f) ||
                !emit_snapshot_check(out, "_cg_old_", &g_old_info) ||
                !promise_outbuf_puts(out, "}\n")) {
                return false;
            }
        }
        if (g_new_info.file_static_count > 0U) {
            if (!promise_outbuf_printf(out, "void ctest_cmp_pure_new_req_%s(void) {\n", f) ||
                !promise_outbuf_printf(out, "    struct _cg_old_%s_given given;\n", f) ||
                !promise_outbuf_printf(out, "    struct _cg_new_%s_given new_given;\n", f) ||
                !promise_outbuf_puts(out, "    memcpy(&new_given, &given, sizeof given);\n") ||
                !promise_outbuf_printf(out, "    _Bool _cg_req = _cg_old_%s_requires(&given);\n", f) ||
                !promise_outbuf_puts(out, "    __CPROVER_assume(_cg_req);\n") ||
                !emit_snapshot_save(out, "_cg_new_", &g_new_info) ||
                !promise_outbuf_printf(out, "    (void)_cg_new_%s_requires(&new_given);\n", f) ||
                !emit_snapshot_check(out, "_cg_new_", &g_new_info) ||
                !promise_outbuf_puts(out, "}\n")) {
                return false;
            }
            if (!promise_outbuf_printf(out, "void ctest_cmp_pure_new_ens_%s(void) {\n", f) ||
                !promise_outbuf_printf(out, "    struct _cg_old_%s_given given;\n", f) ||
                !promise_outbuf_printf(out, "    struct _cg_new_%s_given new_given;\n", f) ||
                !promise_outbuf_printf(out, "    struct _cg_old_%s_got got;\n", f) ||
                !promise_outbuf_printf(out, "    struct _cg_new_%s_got new_got;\n", f) ||
                !promise_outbuf_puts(out, "    memcpy(&new_given, &given, sizeof given);\n") ||
                !promise_outbuf_puts(out, "    memcpy(&new_got, &got, sizeof got);\n") ||
                !promise_outbuf_printf(out, "    _Bool _cg_req = _cg_old_%s_requires(&given);\n", f) ||
                !promise_outbuf_puts(out, "    __CPROVER_assume(_cg_req);\n") ||
                !emit_snapshot_save(out, "_cg_new_", &g_new_info) ||
                !promise_outbuf_printf(out, "    (void)_cg_new_%s_ensures(&new_given, &new_got);\n", f) ||
                !emit_snapshot_check(out, "_cg_new_", &g_new_info) ||
                !promise_outbuf_puts(out, "}\n")) {
                return false;
            }
        }
        if (!promise_outbuf_printf(out, "void ctest_cmp_a_%s(void) {\n", f) ||
            !promise_outbuf_printf(out, "    struct _cg_old_%s_given given;\n", f) ||
            !promise_outbuf_printf(out, "    struct _cg_new_%s_given new_given;\n", f) ||
            !promise_outbuf_puts(out, "    memcpy(&new_given, &given, sizeof given);\n") ||
            !promise_outbuf_printf(out, "    _Bool _old_req = _cg_old_%s_requires(&given);\n", f) ||
            !promise_outbuf_puts(out, "    __CPROVER_assume(_old_req);\n") ||
            !promise_outbuf_printf(out, "    _Bool _new_req = _cg_new_%s_requires(&new_given);\n", f) ||
            !promise_outbuf_puts(out, "    __CPROVER_assert(_new_req, \"A: old requires implies new requires\");\n") ||
            !promise_outbuf_puts(out, "}\n")) {
            return false;
        }
        if (!promise_outbuf_printf(out, "void ctest_cmp_b_%s(void) {\n", f) ||
            !promise_outbuf_printf(out, "    struct _cg_old_%s_given given;\n", f) ||
            !promise_outbuf_printf(out, "    struct _cg_new_%s_given new_given;\n", f) ||
            !promise_outbuf_printf(out, "    struct _cg_old_%s_got got;\n", f) ||
            !promise_outbuf_printf(out, "    struct _cg_new_%s_got new_got;\n", f) ||
            !promise_outbuf_puts(out, "    memcpy(&new_given, &given, sizeof given);\n") ||
            !promise_outbuf_puts(out, "    memcpy(&new_got, &got, sizeof got);\n") ||
            !promise_outbuf_printf(out, "    _Bool _old_req = _cg_old_%s_requires(&given);\n", f) ||
            !promise_outbuf_puts(out, "    __CPROVER_assume(_old_req);\n") ||
            !promise_outbuf_printf(out, "    _Bool _new_ens = _cg_new_%s_ensures(&new_given, &new_got);\n", f) ||
            !promise_outbuf_printf(out, "    _Bool _old_ens = _cg_old_%s_ensures(&given, &got);\n", f) ||
            !promise_outbuf_puts(
                out, "    __CPROVER_assert(!_new_ens || _old_ens, \"B: new ensures implies old ensures\");\n") ||
            !promise_outbuf_puts(out, "}\n")) {
            return false;
        }
        if (!emit_reverse_harness(out, f)) {
            return false;
        }
    }
    return true;
}

static void set_undecided(compare_entry_t *entry, const char *reason) {
    entry->verdict = CMP_UNDECIDED;
    (void)snprintf(entry->reason, sizeof entry->reason, "%s", reason);
}

/* A failed comparison of the static data says more than another failed check of the same predicate. */
static uint32_t find_static_failure(const json_doc_t *doc, uint32_t result_id, const char *fn_name, uint32_t other) {
    char prefix[PROMISE_PROP_MAX];
    (void)snprintf(prefix, sizeof prefix, "%s.assertion.", fn_name);
    for (uint32_t item = json_get(doc, result_id)->first_child; item != JSON_NONE; item = json_get(doc, item)->next_sibling) {
        if (json_str_equals(doc, json_obj_find(doc, item, "status"), "FAILURE") &&
            json_str_starts_with(doc, json_obj_find(doc, item, "property"), prefix)) {
            return item;
        }
    }
    return other;
}

static bool run_purity_harness(const promise_opts_t *cbmc_opts, const char *fn_name, uint32_t expected_assumes,
                               compare_entry_t *entry, const char **error, char *err_out, size_t err_cap) {
    if (!promise_check_goto_assumes(cbmc_opts, fn_name, expected_assumes, error, err_out, err_cap)) {
        return false;
    }
    int exit_code = -1;
    size_t out_len = 0U;
    promise_call_status_t st =
        promise_cbmc_check_fn(cbmc_opts, fn_name, false, &exit_code, &out_len, error, err_out, err_cap);
    if (st == PROMISE_CALL_NOT_FINISHED) {
        set_undecided(entry, "prover did not finish");
        return true;
    }
    if (st != PROMISE_CALL_OK) {
        return false;
    }
    json_doc_t doc;
    uint32_t result_id = JSON_NONE;
    if (!promise_parse_cbmc_doc(promise_stdout_buf(), out_len, exit_code, &doc, &result_id, error)) {
        return false;
    }
    uint32_t first_violation = JSON_NONE;
    uint32_t first_unwind = JSON_NONE;
    if (!promise_scan_results(&doc, result_id, exit_code == 10, &first_violation, &first_unwind, error)) {
        return false;
    }
    if (exit_code == 0) {
        if (first_violation != JSON_NONE || first_unwind != JSON_NONE) {
            *error = "purity check succeeded despite a failing property";
            return false;
        }
        return true;
    }
    if (first_unwind != JSON_NONE) {
        promise_copy_property(&doc, first_unwind, entry->property, sizeof entry->property);
        set_undecided(entry, "unwinding assertion failed in predicate");
        return true;
    }
    if (first_violation != JSON_NONE) {
        char assert_prefix[PROMISE_PROP_MAX];
        (void)snprintf(assert_prefix, sizeof assert_prefix, "%s.assertion.", fn_name);
        first_violation = find_static_failure(&doc, result_id, fn_name, first_violation);
        promise_copy_property(&doc, first_violation, entry->property, sizeof entry->property);
        if (strncmp(entry->property, assert_prefix, strlen(assert_prefix)) == 0) {
            set_undecided(entry, "predicate modifies static data");
        } else {
            set_undecided(entry, "predicate check failed");
        }
        return true;
    }
    *error = "purity check failed without a failing property";
    return false;
}

static bool run_implication_check(const promise_opts_t *cbmc_opts, const char *fn_name, const char *which,
                                  compare_entry_t *entry, const char **error, char *err_out, size_t err_cap) {
    if (!promise_check_goto_assumes(cbmc_opts, fn_name, 1U, error, err_out, err_cap)) {
        return false;
    }
    int exit_code = -1;
    size_t out_len = 0U;
    promise_call_status_t st =
        promise_cbmc_check_fn(cbmc_opts, fn_name, true, &exit_code, &out_len, error, err_out, err_cap);
    if (st == PROMISE_CALL_NOT_FINISHED) {
        set_undecided(entry, "prover did not finish");
        return true;
    }
    if (st != PROMISE_CALL_OK) {
        return false;
    }
    json_doc_t doc;
    uint32_t result_id = JSON_NONE;
    if (!promise_parse_cbmc_doc(promise_stdout_buf(), out_len, exit_code, &doc, &result_id, error)) {
        return false;
    }
    uint32_t first_violation = JSON_NONE;
    uint32_t first_unwind = JSON_NONE;
    if (!promise_scan_results(&doc, result_id, exit_code == 10, &first_violation, &first_unwind, error)) {
        return false;
    }
    if (exit_code == 0) {
        if (first_violation != JSON_NONE || first_unwind != JSON_NONE) {
            *error = "compare check succeeded despite a failing property";
            return false;
        }
        return true;
    }
    if (first_unwind != JSON_NONE) {
        promise_copy_property(&doc, first_unwind, entry->property, sizeof entry->property);
        set_undecided(entry, "unwinding assertion failed in predicate");
        return true;
    }
    if (first_violation != JSON_NONE) {
        char assert_prefix[PROMISE_PROP_MAX];
        (void)snprintf(assert_prefix, sizeof assert_prefix, "%s.assertion.", fn_name);
        promise_copy_property(&doc, first_violation, entry->property, sizeof entry->property);
        if (strncmp(entry->property, assert_prefix, strlen(assert_prefix)) == 0) {
            promise_entry_t trace_entry;
            memset(&trace_entry, 0, sizeof trace_entry);
            promise_extract_trace_values(&doc, first_violation, &trace_entry);
            entry->verdict = CMP_WEAKENED;
            (void)snprintf(entry->failed, sizeof entry->failed, "%s", which);
            memcpy(entry->given, trace_entry.given, sizeof entry->given);
            entry->given_count = trace_entry.given_count;
            if (strcmp(which, "B") == 0) {
                memcpy(entry->got, trace_entry.got, sizeof entry->got);
                entry->got_count = trace_entry.got_count;
            }
            return true;
        }
        set_undecided(entry, "predicate check failed");
        return true;
    }
    *error = "compare check failed without a failing property";
    return false;
}

static bool check_one_compare(const compare_opts_t *opts, const promise_opts_t *cbmc_opts, const merged_item_t *it,
                              compare_entry_t *entry, const char **error, char *err_out, size_t err_cap) {
    memset(entry, 0, sizeof *entry);
    (void)snprintf(entry->name, sizeof entry->name, "%s", it->name);
    if (!it->in_old) {
        entry->verdict = CMP_NEW;
        return true;
    }
    if (!it->in_new) {
        entry->verdict = CMP_REMOVED;
        return true;
    }
    if (opts->new_unwind < opts->old_unwind) {
        entry->verdict = CMP_WEAKENED;
        (void)snprintf(entry->reason, sizeof entry->reason, "new unwind bound is smaller than old unwind bound");
        return true;
    }
    const promise_schema_t *os = &g_old_info.schemas[it->old_idx];
    const promise_schema_t *ns = &g_new_info.schemas[it->new_idx];
    if (!os->has_given || !ns->has_given) {
        set_undecided(entry, "missing given struct");
        return true;
    }
    if (!os->has_got || !ns->has_got) {
        set_undecided(entry, "missing got struct");
        return true;
    }
    if (strcmp(os->given_sig, ns->given_sig) != 0) {
        set_undecided(entry, "given struct members differ");
        return true;
    }
    if (strcmp(os->got_sig, ns->got_sig) != 0) {
        set_undecided(entry, "got struct members differ");
        return true;
    }
    if (g_local_dirty_old_req[it->old_idx] || g_local_dirty_old_ens[it->old_idx] ||
        g_local_dirty_new_req[it->new_idx] || g_local_dirty_new_ens[it->new_idx]) {
        set_undecided(entry, "predicate modifies static data");
        return true;
    }
    char fn[PROMISE_PROP_MAX];
    if (g_old_info.file_static_count > 0U) {
        (void)snprintf(fn, sizeof fn, "ctest_cmp_pure_old_req_%s", it->name);
        if (!run_purity_harness(cbmc_opts, fn, 0U, entry, error, err_out, err_cap)) {
            return false;
        }
        if (entry->verdict != CMP_KEPT) {
            return true;
        }
        (void)snprintf(fn, sizeof fn, "ctest_cmp_pure_old_ens_%s", it->name);
        if (!run_purity_harness(cbmc_opts, fn, 1U, entry, error, err_out, err_cap)) {
            return false;
        }
        if (entry->verdict != CMP_KEPT) {
            return true;
        }
    }
    if (g_new_info.file_static_count > 0U) {
        (void)snprintf(fn, sizeof fn, "ctest_cmp_pure_new_req_%s", it->name);
        if (!run_purity_harness(cbmc_opts, fn, 1U, entry, error, err_out, err_cap)) {
            return false;
        }
        if (entry->verdict != CMP_KEPT) {
            return true;
        }
        (void)snprintf(fn, sizeof fn, "ctest_cmp_pure_new_ens_%s", it->name);
        if (!run_purity_harness(cbmc_opts, fn, 1U, entry, error, err_out, err_cap)) {
            return false;
        }
        if (entry->verdict != CMP_KEPT) {
            return true;
        }
    }
    (void)snprintf(fn, sizeof fn, "ctest_cmp_a_%s", it->name);
    if (!run_implication_check(cbmc_opts, fn, "A", entry, error, err_out, err_cap)) {
        return false;
    }
    if (entry->verdict != CMP_KEPT) {
        return true;
    }
    (void)snprintf(fn, sizeof fn, "ctest_cmp_b_%s", it->name);
    if (!run_implication_check(cbmc_opts, fn, "B", entry, error, err_out, err_cap)) {
        return false;
    }
    return true;
}

static void set_reverse_result(compare_entry_t *entry, compare_entry_t *reverse) {
    if (reverse->verdict == CMP_WEAKENED) {
        entry->stronger = CMP_STRONGER_TRUE;
    } else if (reverse->verdict == CMP_UNDECIDED) {
        entry->stronger = CMP_STRONGER_NULL;
    } else {
        entry->stronger = CMP_STRONGER_FALSE;
    }
}

static void check_reverse_one(const compare_opts_t *opts, const promise_opts_t *cbmc_opts,
                              const merged_item_t *it, compare_entry_t *entry) {
    if (opts->new_unwind > opts->old_unwind) {
        entry->stronger = CMP_STRONGER_TRUE;
        return;
    }
    compare_entry_t reverse;
    memset(&reverse, 0, sizeof reverse);
    (void)snprintf(reverse.name, sizeof reverse.name, "%s", it->name);
    char fn[PROMISE_PROP_MAX];
    const char *ignored_error = NULL;
    char ignored_tail[PROMISE_STDERR_LIMIT_BYTES];
    ignored_tail[0] = '\0';
    (void)snprintf(fn, sizeof fn, "ctest_cmp_ra_%s", it->name);
    if (!run_implication_check(cbmc_opts, fn, "A", &reverse, &ignored_error, ignored_tail, sizeof ignored_tail)) {
        entry->stronger = CMP_STRONGER_NULL;
        return;
    }
    if (reverse.verdict != CMP_KEPT) {
        set_reverse_result(entry, &reverse);
        return;
    }
    memset(&reverse, 0, sizeof reverse);
    (void)snprintf(reverse.name, sizeof reverse.name, "%s", it->name);
    (void)snprintf(fn, sizeof fn, "ctest_cmp_rb_%s", it->name);
    if (!run_implication_check(cbmc_opts, fn, "B", &reverse, &ignored_error, ignored_tail, sizeof ignored_tail)) {
        entry->stronger = CMP_STRONGER_NULL;
        return;
    }
    set_reverse_result(entry, &reverse);
}

static bool put_model(promise_outbuf_t *out) {
    size_t length = 0U;
    const char *model = compare_texts_model(&length);
    return promise_outbuf_append(out, model, length);
}

static bool build_inspect_file(const char *src, size_t len, char names[][PROMISE_NAME_MAX], uint32_t count,
                               char out_path[PROMISE_PATH_MAX], const char **error) {
    promise_outbuf_t out = {g_combined_buf, sizeof g_combined_buf - 1U, 0U, false};
    if (!put_model(&out) || !promise_outbuf_append(&out, src, len) ||
        !promise_outbuf_printf(&out, "\n# 1 \"%s\"\n", PROMISE_HARNESS_FILE)) {
        *error = "inspection file exceeds buffer limit";
        return false;
    }
    for (uint32_t i = 0U; i < count; i++) {
        const char *f = names[i];
        if (!promise_outbuf_printf(&out, "void ctest_cmp_inspect_%s(void) {\n", f) ||
            !promise_outbuf_printf(&out, "    struct %s_given given;\n", f) ||
            !promise_outbuf_printf(&out, "    struct %s_got got;\n", f) ||
            !promise_outbuf_printf(&out, "    (void)%s_requires(&given);\n", f) ||
            !promise_outbuf_printf(&out, "    (void)%s_ensures(&given, &got);\n", f) ||
            !promise_outbuf_puts(&out, "}\n")) {
            *error = "inspection file exceeds buffer limit";
            return false;
        }
    }
    return promise_write_temp_file(out.buf, out.len, out_path, error);
}

static bool read_side(const compare_opts_t *opts, uint32_t which, const char **text, size_t *length, uint32_t count,
                      const char **error) {
    compare_side_t side = {which == 0U ? opts->old_path : opts->new_path, g_side_text[which], *length,
                           sizeof g_side_text[which], which == 0U ? g_old_names : g_new_names, count, which != 0U};
    memcpy(side.text, *text, *length);
    if (!compare_texts_read(opts, &side, g_digests[which], error)) {
        return false;
    }
    *text = side.text;
    *length = side.length;
    return true;
}

/* A text that the prover may read in another way than the compiler gets no answer at all: whatever the checks say, and nothing comes after it.
 * The checks run all the same, because a fault that they find is no verdict either, and names the function. Without a body there is no check. */
static bool judge_entry(const compare_opts_t *opts, const promise_opts_t *cbmc_opts, const merged_item_t *item,
                        bool texts_differ, compare_entry_t *entry, const char **error, char *err_out, size_t err_cap) {
    bool both = item->in_old && item->in_new;
    if (!(both && compare_texts_outside()) && !check_one_compare(opts, cbmc_opts, item, entry, error, err_out, err_cap)) {
        return false;
    }
    if (item->in_new && compare_texts_unclear(!item->in_old) != NULL) {
        memset(entry, 0, sizeof *entry);
        (void)snprintf(entry->name, sizeof entry->name, "%s", item->name);
        set_undecided(entry, compare_texts_unclear(!item->in_old));
        return true;
    }
    bool same = both && compare_texts_same(&g_digests[0][item->old_idx], &g_digests[1][item->new_idx]);
    if (same && entry->verdict == CMP_WEAKENED && entry->failed[0] != '\0') {
        memset(entry, 0, sizeof *entry);
        (void)snprintf(entry->name, sizeof entry->name, "%s", item->name);
    }
    if (same && entry->verdict == CMP_KEPT && opts->new_unwind == opts->old_unwind) {
        entry->stronger = texts_differ ? CMP_STRONGER_FALSE : entry->stronger;
    } else if (texts_differ && entry->verdict == CMP_KEPT) {
        check_reverse_one(opts, cbmc_opts, item, entry);
    }
    if (both) {
        compare_texts_judge(&g_digests[0][item->old_idx], &g_digests[1][item->new_idx], entry);
    }
    return true;
}

static bool any_new(uint32_t count) {
    for (uint32_t i = 0U; i < count; i++) {
        if (g_merged[i].in_new && !g_merged[i].in_old) {
            return true;
        }
    }
    return false;
}

/* The new side with the number of its promises, the number of all promises, and the place for what a tool says about a fault. */
typedef struct {
    const char *text;
    size_t length;
    uint32_t count;
    uint32_t merged;
    char *err_out;
    size_t err_cap;
} side_text_t;

/* No promise stands on both sides, or the bound alone decides. A new promise has nothing to be compared with, but its words count from now on. */
static bool judge_without_prover(const compare_opts_t *opts, const side_text_t *side, compare_entry_t *entries, const char **error) {
    const char *text = side->text;
    size_t length = side->length;
    compare_texts_reset();
    if (any_new(side->merged) && !read_side(opts, 1U, &text, &length, side->count, error)) {
        return false;
    }
    for (uint32_t i = 0U; i < side->merged; i++) {
        if (!check_one_compare(opts, NULL, &g_merged[i], &entries[i], error, side->err_out, side->err_cap)) {
            return false;
        }
        if (entries[i].verdict == CMP_NEW && compare_texts_unclear(true) != NULL) {
            set_undecided(&entries[i], compare_texts_unclear(true));
        }
    }
    return true;
}

bool compare_run(const compare_opts_t *opts, const char *old_src, size_t old_len, const char *new_src, size_t new_len,
                 compare_entry_t *entries, uint32_t *out_count, const char **error, char *err_out, size_t err_cap) {
    if (!promise_check_pragmas(old_src, old_len, error) || !promise_check_pragmas(new_src, new_len, error)) {
        return false;
    }
    uint32_t old_count = 0U;
    uint32_t new_count = 0U;
    if (!promise_discover_ex(old_src, old_len, true, g_old_names, &old_count, error)) {
        return false;
    }
    if (!promise_discover_ex(new_src, new_len, true, g_new_names, &new_count, error)) {
        return false;
    }
    uint32_t merged_count = 0U;
    if (!merge_promises(old_count, new_count, opts->only_function, &merged_count, error)) {
        return false;
    }
    bool need_cbmc = false;
    for (uint32_t i = 0U; i < merged_count; i++) {
        if (g_merged[i].in_old && g_merged[i].in_new && opts->new_unwind >= opts->old_unwind) {
            need_cbmc = true;
            break;
        }
    }
    if (!need_cbmc) {
        *out_count = merged_count;
        side_text_t side = {new_src, new_len, new_count, merged_count, err_out, err_cap};
        return judge_without_prover(opts, &side, entries, error);
    }
    bool texts_differ = old_len != new_len || memcmp(old_src, new_src, old_len) != 0;
    promise_source_text_t written[2] = {{old_src, old_len}, {new_src, new_len}};
    compare_texts_reset();
    if (!read_side(opts, 0U, &old_src, &old_len, old_count, error) ||
        !read_side(opts, 1U, &new_src, &new_len, new_count, error)) {
        return false;
    }
    char old_inspect_path[PROMISE_PATH_MAX];
    char new_inspect_path[PROMISE_PATH_MAX];
    if (!build_inspect_file(old_src, old_len, g_old_names, old_count, old_inspect_path, error)) {
        return false;
    }
    if (!build_inspect_file(new_src, new_len, g_new_names, new_count, new_inspect_path, error)) {
        (void)unlink(old_inspect_path);
        return false;
    }
    bool insp_ok =
        load_file_info(opts, old_inspect_path, g_old_names, old_count, &g_old_info, error, err_out, err_cap) &&
        load_file_info(opts, new_inspect_path, g_new_names, new_count, &g_new_info, error, err_out, err_cap) &&
        scan_local_static_writes(opts, old_inspect_path, g_old_names, old_count, &g_old_info, g_local_dirty_old_req,
                                 g_local_dirty_old_ens, error, err_out, err_cap) &&
        scan_local_static_writes(opts, new_inspect_path, g_new_names, new_count, &g_new_info, g_local_dirty_new_req,
                                 g_local_dirty_new_ens, error, err_out, err_cap);
    (void)unlink(old_inspect_path);
    (void)unlink(new_inspect_path);
    if (!insp_ok) {
        return false;
    }

    promise_sys_state_t sys;
    promise_sys_state_init(&sys);
    if (!promise_sys_compute_shared(old_src, old_len, new_src, new_len, &sys, error)) {
        return false;
    }
    promise_guard_set_compare_sources(written[0].text, written[0].length, written[1].text, written[1].length, &sys);
    promise_outbuf_t combined = {g_combined_buf, sizeof g_combined_buf - 1U, 0U, false};
    if (!put_model(&combined)) {
        *error = "combined file exceeds buffer limit";
        return false;
    }
    if (!promise_rename_emit(old_src, old_len, "_cg_old_", false, &sys, &combined, error)) {
        return false;
    }
    if (!promise_rename_emit(new_src, new_len, "_cg_new_", true, &sys, &combined, error)) {
        return false;
    }
    if (!emit_harness(&combined, g_merged, merged_count, sys.has_memcpy_decl, opts)) {
        *error = "combined file exceeds buffer limit";
        return false;
    }
    char temp_path[PROMISE_PATH_MAX];
    if (!promise_write_temp_file(combined.buf, combined.len, temp_path, error)) {
        return false;
    }
    promise_opts_t cbmc_opts = {opts->cbmc_path, opts->cpp_path, NULL, opts->cbmc_env, temp_path, NULL, opts->arch,
                                opts->old_unwind};
    bool ok = true;
    for (uint32_t i = 0U; i < merged_count; i++) {
        if (!judge_entry(opts, &cbmc_opts, &g_merged[i], texts_differ, &entries[i], error, err_out, err_cap)) {
            ok = false;
            break;
        }
    }
    (void)unlink(temp_path);
    if (ok && !promise_guard_check_tokens(error)) {
        if (err_cap > 0U) {
            err_out[0] = '\0';
        }
        ok = false;
    }
    if (ok) {
        *out_count = merged_count;
    }
    return ok;
}

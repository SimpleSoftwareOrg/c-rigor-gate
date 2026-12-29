#ifndef PROMISE_PROOF_RULES_H
#define PROMISE_PROOF_RULES_H

#include "json.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool promise_conflict_text(const char *text);

bool promise_check_no_body_result(const json_doc_t *doc, uint32_t result_id, const char **error);

#endif

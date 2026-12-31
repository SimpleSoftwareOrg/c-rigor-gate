#ifndef RIGOR_STRUCTURE_SHARED_H
#define RIGOR_STRUCTURE_SHARED_H

#include "structure_data.h"

enum { STRUCTURE_SCHEMA_PLAIN = 1, STRUCTURE_SCHEMA_SHARED = 3, STRUCTURE_SCHEMA_HOUSE = 4, STRUCTURE_SHARED_LISTS = 4 };

struct structure_shared_list {
    struct structure_facts rows;
    bool *used;
};

struct structure_shared {
    bool given;
    bool is_house;
    struct structure_shared_list lists[STRUCTURE_SHARED_LISTS];
};

bool structure_shares_rows(const struct json_value *document);
bool structure_shared_parse(const struct facts_reader *reader, const struct json_value *document, struct structure_shared *shared);
bool structure_shared_records(const struct facts_reader *reader, const struct structure_entry *entry, const char *kind, struct structure_facts *facts);
bool structure_shared_all_used(const struct facts_reader *reader, const struct structure_shared *shared);

#endif

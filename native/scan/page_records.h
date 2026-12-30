#ifndef RIGOR_SCAN_PAGE_RECORDS_H
#define RIGOR_SCAN_PAGE_RECORDS_H

#include "conversions.h"

struct page_record {
    unsigned room;
    unsigned total;
    size_t room_place;
    size_t total_place;
    struct text total_name;
};

struct page_records {
    struct unit_scan *scan;
    struct list records;
    struct id_map by_type;
    struct id_map by_record;
};

void page_records_open(struct page_records *pages, struct unit_scan *scan);
const struct page_record *page_record_of(const struct page_records *pages, struct text type);

#endif

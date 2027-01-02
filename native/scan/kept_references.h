#ifndef RIGOR_SCAN_KEPT_REFERENCES_H
#define RIGOR_SCAN_KEPT_REFERENCES_H

#include "conversions.h"

void kept_open(struct unit_scan *scan);
void kept_note(struct unit_scan *scan, struct node *node);
bool kept_is_handed_on(struct unit_scan *scan, const struct node *node);

#endif

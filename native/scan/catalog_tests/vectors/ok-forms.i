extern const ev_entry forms_opened_entry, forms_closed_entry, forms_other_entry;
enum { FORMS_PLACE = 3, FORMS_BYTES = 64, FORMS_WORDS = FORMS_BYTES / 4, FORMS_NEAR = 1, FORMS_FAR = 1 << 1, FORMS_LAST = 4 };
typedef struct forms_opened {
    uint64_t flags;
    int64_t place;
    uint64_t share;
} forms_opened;
typedef struct forms_closed {
    uint64_t order[1];
} forms_closed;
static const ev_field forms_opened_fields[] = {
    {.name = "flags", .scalar = EV_U64, .offset = __builtin_offsetof(forms_opened, flags), .count = 1, .bounded = 1,
     .low = FORMS_NEAR | FORMS_FAR, .high = FORMS_NEAR | FORMS_FAR | FORMS_LAST << 2 + 1},
    {.name = "place", .scalar = EV_I64, .offset = __builtin_offsetof(forms_opened, place), .count = 1, .bounded = 1,
     .low = -(7 / 2), .high = (1LL << (FORMS_PLACE + 40)) - 1},
    {.name = "share", .scalar = EV_U64, .offset = __builtin_offsetof(forms_opened, share), .count = 1, .bounded = 1,
     .low = FORMS_WORDS, .high = (9223372036854775807L) / FORMS_BYTES / 2 * 2},
};
static const ev_field forms_closed_fields[] = {
    {.name = "order", .scalar = EV_U64, .offset = __builtin_offsetof(forms_closed, order), .count = 1},
};
const ev_entry forms_opened_entry = {
    .name = "forms.opened", .border = EV_INTERNAL, .use = EV_CONSUMED, .fixed_bytes = sizeof(forms_opened),
    .fields = forms_opened_fields, .field_count = sizeof forms_opened_fields / sizeof forms_opened_fields[0]};
const ev_entry forms_closed_entry = {
    .name = "forms.closed", .border = EV_INTERNAL, .use = EV_CONSUMED, .fixed_bytes = sizeof(forms_closed),
    .fields = forms_closed_fields, .field_count = sizeof forms_closed_fields / sizeof forms_closed_fields[0]};
static const ev_entry *const forms_entries[] = {&forms_opened_entry, &forms_closed_entry};
const ev_catalog forms_catalog = {
    .name = "shop.forms", .scope = 2, .entries = forms_entries, .entry_count = sizeof forms_entries / sizeof forms_entries[0]};

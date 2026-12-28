#include "promises_pairs.h"

#include "buffer.h"
#include "sha256.h"

struct binding_place {
    size_t left;
    size_t right;
    int order;
};

int promises_file_step(const struct file_list *base, size_t left, const struct file_list *head, size_t right)
{
    if (right == head->count) {
        return -1;
    }
    if (left == base->count) {
        return 1;
    }
    return text_compare(base->items[left].path, head->items[right].path);
}

static int compare_text_step(const struct text_set *left, size_t idx_left, const struct text_set *right, size_t idx_right)
{
    if (idx_right == right->count) {
        return -1;
    }
    if (idx_left == left->count) {
        return 1;
    }
    return text_compare(left->items[idx_left], right->items[idx_right]);
}

static void add_file_keys(struct buffer *keys, struct text path, const struct promise_file_data *base,
                          const struct promise_file_data *head)
{
    struct text nothing = {NULL, 0};
    const struct text_set empty = {&nothing, 0};
    const struct text_set *left = base != NULL ? &base->names : &empty;
    const struct text_set *right = head != NULL ? &head->names : &empty;
    size_t idx_left = 0;
    size_t idx_right = 0;
    while (idx_left < left->count || idx_right < right->count) {
        int order = compare_text_step(left, idx_left, right, idx_right);
        struct text name = order <= 0 ? left->items[idx_left] : right->items[idx_right];
        struct promise_key key = {path, name, base, head};
        buffer_add(keys, (const char *)&key, sizeof key);
        idx_left += order <= 0 ? 1 : 0;
        idx_right += order >= 0 ? 1 : 0;
    }
}

static void collect_pair_keys(struct buffer *keys, const struct file_list *base, const struct file_list *head)
{
    size_t left = 0;
    size_t right = 0;
    while (left < base->count || right < head->count) {
        int order = promises_file_step(base, left, head, right);
        const struct promise_file_data *left_file = order <= 0 ? &base->items[left] : NULL;
        const struct promise_file_data *right_file = order >= 0 ? &head->items[right] : NULL;
        struct text path = order <= 0 ? base->items[left].path : head->items[right].path;
        add_file_keys(keys, path, left_file, right_file);
        left += order <= 0 ? 1 : 0;
        right += order >= 0 ? 1 : 0;
    }
}

const struct promise_key *promises_keys_collect(struct arena *arena, const struct file_list *base, const struct file_list *head,
                                                size_t *count)
{
    struct buffer *keys = arena_allocate(arena, sizeof *keys);
    buffer_start(keys, arena);
    collect_pair_keys(keys, base, head);
    *count = keys->length / sizeof(struct promise_key);
    return (const struct promise_key *)(const void *)keys->bytes;
}

static struct text content_hash(struct arena *arena, const struct blob_store *store, struct text blob)
{
    size_t position = text_set_position(&store->names, blob);
    return sha256_text(arena, store->contents[position]);
}

static void add_binding_side(const struct promise_binding_inputs *inputs, struct promise_binding_file *binding,
                             const struct promise_file_data *item, bool base_side)
{
    binding->path = item->path;
    struct text digest = content_hash(inputs->arena, inputs->store, item->blob);
    if (base_side) {
        binding->old_sha256 = digest;
        binding->has_old = true;
    } else {
        binding->new_sha256 = digest;
        binding->has_new = true;
    }
}

static void add_binding_step(const struct promise_binding_inputs *inputs, struct binding_place place, struct buffer *out)
{
    struct promise_binding_file binding = {{NULL, 0}, {NULL, 0}, {NULL, 0}, false, false};
    if (place.order <= 0 && inputs->base->items[place.left].is_source && inputs->base->items[place.left].names.count > 0) {
        add_binding_side(inputs, &binding, &inputs->base->items[place.left], true);
    }
    if (place.order >= 0 && inputs->head->items[place.right].is_source && inputs->head->items[place.right].names.count > 0) {
        add_binding_side(inputs, &binding, &inputs->head->items[place.right], false);
    }
    if (binding.has_old || binding.has_new) {
        buffer_add(out, (const char *)&binding, sizeof binding);
    }
}

static void collect_bindings(const struct promise_binding_inputs *inputs, struct buffer *out)
{
    size_t left = 0;
    size_t right = 0;
    while (left < inputs->base->count || right < inputs->head->count) {
        int order = promises_file_step(inputs->base, left, inputs->head, right);
        add_binding_step(inputs, (struct binding_place){left, right, order}, out);
        left += order <= 0 ? 1 : 0;
        right += order >= 0 ? 1 : 0;
    }
}

void promises_bindings_build(const struct promise_binding_inputs *inputs, struct promise_report *report)
{
    struct buffer *out = arena_allocate(inputs->arena, sizeof *out);
    buffer_start(out, inputs->arena);
    collect_bindings(inputs, out);
    report->bindings = (struct promise_binding_file *)(void *)out->bytes;
    report->binding_count = out->length / sizeof(struct promise_binding_file);
}

#include "text_marks.h"

#include "tree.h"

static bool g_used;

void text_marks_reset(void)
{
    g_used = false;
}

bool text_marks_used(void)
{
    return g_used;
}

void text_marks_use(void)
{
    g_used = true;
}

text_change_t text_marks_at(uint32_t node, uint32_t offset, const char *before)
{
    text_change_t change = {tree_unit_of(node), offset, before, "", 0U, 0U, 0U, false};
    return change;
}

bool text_marks_wrap(uint32_t node, const char *before, const char *after, const char **error)
{
    g_used = true;
    text_change_t open = text_marks_at(node, tree_node(node)->offset, before);
    text_change_t close = text_marks_at(node, tree_node(node)->end, after);
    return text_patch_open(&open, error) && text_patch_close(&close, error);
}

static text_change_t copy_at(uint32_t node, uint32_t offset, uint32_t copied, text_frame_t frame)
{
    text_change_t change = text_marks_at(node, offset, frame.before);
    change.after = frame.after;
    change.copy_from = tree_node(copied)->offset;
    change.copy_end = tree_node(copied)->end;
    g_used = true;
    return change;
}

bool text_marks_copy_before(uint32_t node, uint32_t copied, text_frame_t frame, const char **error)
{
    text_change_t change = copy_at(node, tree_node(node)->offset, copied, frame);
    return text_patch_open(&change, error);
}

bool text_marks_copy_after(uint32_t node, uint32_t copied, text_frame_t frame, const char **error)
{
    text_change_t change = copy_at(node, tree_node(node)->end, copied, frame);
    return text_patch_close(&change, error);
}

bool text_marks_sign(uint32_t node, uint32_t offset, const char *text, const char **error)
{
    text_change_t change = text_marks_at(node, offset, text);
    change.takes = 1U;
    return text_patch_close(&change, error);
}

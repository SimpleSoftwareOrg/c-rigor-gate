#include "embedded.h"

#include "embed_copy.h"
#include "file_io.h"
#include "json.h"
#include "native_text.h"
#include "overlay.h"
#include "scratch.h"

bool embedded_compile(struct work work, const struct embedded *embedded, const char *const *added, struct finished_process *finished)
{
    struct list words = {NULL, 0, 0};
    for (size_t i = 0; i < embedded->command->count; i++) {
        list_add_text(work.arena, &words, list_text(embedded->command, i));
    }
    for (size_t i = 0; added[i] != NULL; i++) {
        list_add_text(work.arena, &words, text_of(added[i]));
    }
    if (embedded->overlay != NULL) {
        list_add_text(work.arena, &words, text_of("-ivfsoverlay"));
        list_add_text(work.arena, &words, text_of(embedded->overlay));
    }
    list_add_text(work.arena, &words, text_of(embedded->source));
    return process_run(work, &words, finished);
}

static bool write_copy(struct work work, struct embedded *embedded, struct text text)
{
    const char *path = scratch_path(work.arena, embedded->scratch, "embedded.c");
    struct json_value *names = json_new(work.arena, JSON_ARRAY);
    json_append(work.arena, names, json_string(work.arena, native_text_decode(work.arena, embedded->source)));
    embedded->overlay = scratch_path(work.arena, embedded->scratch, "overlay.json");
    embedded->data = text;
    return file_write_atomic(work.arena, path, text, work.failure) && overlay_write(work, embedded->overlay, names, path);
}

static bool copy_agrees(struct work work, const struct embedded *embedded, const struct embed_copy *copy)
{
    static const char *const print[] = {"-E", NULL};
    const struct embedded whole = {.source = embedded->source, .command = embedded->command};
    struct finished_process of_whole;
    struct finished_process of_copy;
    return embedded_compile(work, &whole, print, &of_whole) && embedded_compile(work, embedded, print, &of_copy) &&
           of_whole.return_code == 0 && of_copy.return_code == 0 &&
           embed_copy_agrees(work.arena, copy, of_whole.output, of_copy.output);
}

bool embedded_open(struct work work, const char *source, const struct list *command, struct embedded *embedded)
{
    struct embed_copy copy;
    *embedded = (struct embedded){.source = source, .command = command};
    if (!file_read(work.arena, source, &embedded->data, work.failure)) {
        return false;
    }
    embedded->whole = embedded->data;
    if (!embed_copy_make(work.arena, embedded->data, &copy)) {
        return true;
    }
    if (!scratch_open(work, &embedded->scratch) || !write_copy(work, embedded, copy.text)) {
        return false;
    }
    if (!copy_agrees(work, embedded, &copy)) {
        embedded_read_whole(embedded);
    }
    return !work.failure->raised;
}

void embedded_read_whole(struct embedded *embedded)
{
    embedded->overlay = NULL;
    embedded->data = embedded->whole;
}

bool embedded_close(struct work work, const struct embedded *embedded)
{
    return embedded->scratch.length == 0 || scratch_close(work, embedded->scratch);
}

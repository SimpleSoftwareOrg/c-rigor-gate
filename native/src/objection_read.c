#define _POSIX_C_SOURCE 200809L

#include "objection_internal.h"

#include "buffer.h"
#include "file_io.h"
#include "json_read.h"
#include "promise_path.h"
#include "repo_path.h"

#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static bool refuse_file(struct objection_problem *problem, const char *message, struct text key)
{
    objection_refuse(problem, key, text_of(message));
    return false;
}

static int root_key_index(struct text key)
{
    if (text_is(key, "path")) {
        return 0;
    }
    if (text_is(key, "function")) {
        return 1;
    }
    if (text_is(key, "given")) {
        return 2;
    }
    return -1;
}

static bool check_root_keys(const struct json_value *root, struct objection_problem *problem)
{
    bool seen[3] = {false, false, false};
    for (size_t i = 0; i < root->count; i++) {
        int index = root_key_index(root->members[i].key);
        if (index < 0) {
            objection_refuse(problem, root->members[i].key, text_of("unknown key"));
            return false;
        }
        seen[index] = true;
    }
    static const char *const names[] = {"path", "function", "given"};
    for (size_t i = 0; i < 3; i++) {
        if (!seen[i]) {
            objection_refuse(problem, text_of(names[i]), text_of("missing key"));
            return false;
        }
    }
    return true;
}

static bool check_path_value(const struct json_value *value, struct objection *objection,
                             struct objection_problem *problem)
{
    if (value->kind != JSON_STRING) {
        return refuse_file(problem, "path is not a string", text_of("path"));
    }
    if (value->string.length > OBJECTION_PATH_MAX) {
        return refuse_file(problem, "path is longer than 1024 bytes", text_of("path"));
    }
    struct text prefix;
    bool shape_ok = repo_path_unsafe_reason(value->string) == NULL && promise_path(value->string, &prefix) &&
                    text_ends_with(value->string, text_of(".c"));
    if (!shape_ok) {
        return refuse_file(problem, "path is not a product-relative .c file under promises", text_of("path"));
    }
    objection->path = value->string;
    return true;
}

static bool check_function_value(const struct json_value *value, struct objection *objection,
                                 struct objection_problem *problem)
{
    if (value->kind != JSON_STRING) {
        return refuse_file(problem, "function is not a string", text_of("function"));
    }
    if (value->string.length > OBJECTION_FUNCTION_MAX) {
        return refuse_file(problem, "function is longer than 128 bytes", text_of("function"));
    }
    if (!objection_identifier(value->string)) {
        return refuse_file(problem, "function is not a C identifier", text_of("function"));
    }
    objection->function = value->string;
    return true;
}

static bool check_given_value(const struct json_value *value, struct objection *objection,
                              struct objection_problem *problem)
{
    if (!objection_check_given(value, problem)) {
        return false;
    }
    objection->given = value;
    return true;
}

bool objection_parse(struct arena *arena, struct text bytes, struct objection *objection, struct objection_problem *problem)
{
    if (bytes.length > OBJECTION_FILE_MAX) {
        return refuse_file(problem, "file is larger than 16384 bytes", text_of(""));
    }
    struct json_value *root = NULL;
    struct failure failure;
    failure_clear(&failure);
    if (!json_parse(arena, bytes, &root, &failure)) {
        objection_refuse(problem, text_of(""), failure.message);
        return false;
    }
    if (root->kind != JSON_OBJECT) {
        return refuse_file(problem, "root is not an object", text_of(""));
    }
    if (!check_root_keys(root, problem)) {
        return false;
    }
    return check_path_value(json_get_literal(root, "path"), objection, problem) &&
           check_function_value(json_get_literal(root, "function"), objection, problem) &&
           check_given_value(json_get_literal(root, "given"), objection, problem);
}

static bool read_regular(struct arena *arena, int descriptor, struct text *bytes, struct objection_problem *problem)
{
    struct stat status;
    if (fstat(descriptor, &status) != 0) {
        return refuse_file(problem, "cannot inspect objection file", text_of(""));
    }
    if (!S_ISREG(status.st_mode)) {
        return refuse_file(problem, "objection is not a regular file", text_of(""));
    }
    if (status.st_size > OBJECTION_FILE_MAX) {
        return refuse_file(problem, "file is larger than 16384 bytes", text_of(""));
    }
    if (!file_read_descriptor(arena, descriptor, bytes)) {
        return refuse_file(problem, "cannot read objection file", text_of(""));
    }
    return bytes->length <= OBJECTION_FILE_MAX ||
           refuse_file(problem, "file is larger than 16384 bytes", text_of(""));
}

static bool open_refusal(struct objection_problem *problem, int error_number)
{
    if (error_number == ELOOP) {
        return refuse_file(problem, "objection file is a symbolic link", text_of(""));
    }
    if (error_number == ENOENT) {
        return refuse_file(problem, "objection file does not exist", text_of(""));
    }
    return refuse_file(problem, "cannot open objection file", text_of(""));
}

bool objection_read_file(struct arena *arena, const char *file, struct objection *objection,
                         struct objection_problem *problem)
{
    int descriptor = open(file, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (descriptor < 0) {
        return open_refusal(problem, errno);
    }
    struct text bytes;
    bool okay = read_regular(arena, descriptor, &bytes, problem);
    close(descriptor);
    return okay && objection_parse(arena, bytes, objection, problem);
}

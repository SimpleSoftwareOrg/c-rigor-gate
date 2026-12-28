#include "promise_path.h"

bool promise_path(struct text path, struct text *prefix)
{
    size_t start = 0;
    for (size_t i = 0; i < path.length; i++) {
        if (path.bytes[i] != '/') {
            continue;
        }
        struct text segment = {path.bytes + start, i - start};
        if (text_is(segment, "promises")) {
            *prefix = (struct text){path.bytes, start > 0 ? start - 1 : 0};
            return true;
        }
        start = i + 1;
    }
    return false;
}

bool promise_package_removed(struct text prefix, const struct text *paths, size_t count)
{
    if (prefix.length == 0) {
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        struct text path = paths[i];
        bool below = path.length > prefix.length && text_starts_with(path, prefix) &&
                     path.bytes[prefix.length] == '/';
        if (below) {
            return false;
        }
    }
    return true;
}

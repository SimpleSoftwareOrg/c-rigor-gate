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

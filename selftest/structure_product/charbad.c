/* Plain char widened and compared: the answer depends on the signedness of char. One plain-char-arithmetic finding. */
#include <stdint.h>
static const int32_t char_high = 0x80;

int32_t is_high(const char *s, int32_t i)
{
    return (int)s[i] >= char_high;
}

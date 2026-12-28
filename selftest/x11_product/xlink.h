#ifndef XLINK_H
#define XLINK_H

#include <stdint.h>

/* 1 if XOpenDisplay(":99999") returned NULL (no such display; needs no X server), else 0. */
__attribute__((warn_unused_result))
int32_t xlink_open_fails(void);
/* XStringToKeysym("a") == XK_a (a pure table lookup inside libX11), 1 or 0. */
__attribute__((warn_unused_result))
int32_t xlink_keysym_a(void);

#endif

/* What a shared object of `c_shared` brings itself (docs/toolchain.md "One part as a shared object"): the functions of the C library that the
 * compiler and mbedtls ask for beyond memcpy, memset, memmove and memcmp, which the program gives. No allocation, no state, plain byte loops.
 * rules/shared.bzl compiles it with -ffreestanding (so -fno-builtin): clang does not turn a loop back into a call of the function it is in.
 * No function here calls another, but bcmp: it is what clang makes of a memcmp whose order nobody asks for, so it goes back to the program's memcmp.
 * That one may stop at the first byte that differs, so a comparison of secrets must not lean on bcmp or memcmp.
 * selftest/shared.sh reads the code: that call is the only one.
 * The linker takes what a file uses. Hidden: neither the program nor another file sees them.
 */
#define _GNU_SOURCE
#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>

size_t strlen(const char *text) {
    size_t length = 0;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

int bcmp(const void *left, const void *right, size_t length) {
    return memcmp(left, right, length);
}

/* C's memchr and strchr give a pointer that is not const into const memory: it goes through uintptr_t, as -Wcast-qual demands. */
void *memchr(const void *bytes, int wanted, size_t length) {
    const unsigned char *each = bytes;
    unsigned byte = (unsigned)wanted & UCHAR_MAX;
    for (size_t index = 0; index < length; index++) {
        if (each[index] == byte) {
            return (void *)(uintptr_t)(each + index);
        }
    }
    return NULL;
}

char *strchr(const char *text, int wanted) {
    unsigned byte = (unsigned)wanted & UCHAR_MAX;
    for (size_t index = 0;; index++) {
        unsigned char here = (unsigned char)text[index];
        if (here == byte) {
            return (char *)(uintptr_t)(text + index);
        }
        if (here == '\0') {
            return NULL;
        }
    }
}

int strcmp(const char *left, const char *right) {
    size_t index = 0;
    while (left[index] == right[index] && left[index] != '\0') {
        index++;
    }
    return (int)(unsigned char)left[index] - (int)(unsigned char)right[index];
}

int strncmp(const char *left, const char *right, size_t length) {
    for (size_t index = 0; index < length; index++) {
        unsigned char one = (unsigned char)left[index];
        unsigned char other = (unsigned char)right[index];
        if (one != other || one == '\0') {
            return (int)one - (int)other;
        }
    }
    return 0;
}

/* volatile: each byte is written, whatever the compiler knows about the memory afterwards. */
void explicit_bzero(void *bytes, size_t length) {
    volatile unsigned char *each = bytes;
    for (size_t index = 0; index < length; index++) {
        each[index] = 0;
    }
}

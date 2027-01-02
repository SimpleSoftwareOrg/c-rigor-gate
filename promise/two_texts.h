/* One source, one text. The release build compiles a source in every flavour: for a program, and for a shared object with -fPIC. The action
 * that preprocesses a text does it in all of them (rules/flavours.bzl). When the texts are not the same, it puts two lines in front:
 *
 *   #pragma gate two_texts SHA256     the digest of the other text, so that a comparison of two texts sees a change there too
 *   # LINE "FILE"                     the first place that differs
 *
 * A proof from such a text would be about one of the libraries only, so the runner refuses it.
 *
 * `two_readings` in place of `two_texts` marks the base of a comparison in a grade: it has no targets, and its text depends on the place where it is read,
 * so its release build may have had another one (rules/readings.bzl). A head of that kind ends the action without an answer. */
#ifndef PROMISE_TWO_TEXTS_H
#define PROMISE_TWO_TEXTS_H

#include <stdbool.h>
#include <stddef.h>

/* Whether these are the words after `#pragma` of such a line. Only then does a check of the pragmas leave the line to two_texts_refuse. */
bool two_texts_words(const char *words, size_t length);

/* The bytes of such a line at the begin of a text, or 0. */
size_t two_texts_line(const char *text, size_t length);

/* Refuses the text of a unit whose pragma stands at `offset`. */
void two_texts_refuse(const char *text, size_t length, size_t offset, const char *shown_path);

#endif

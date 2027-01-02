#!/usr/bin/env bash
# Self-test of c_shared: a library becomes one shared object that a test opens with dlopen, two builds in two folders give the same bytes,
# and each wrong library is refused with the name of what is wrong. Needs only bash and Buck2.
# SHARED_PRODUCT=DIR: a product whose cell `gate` is this checkout; by default this checkout itself. SHARED_BUCK2: the Buck2 command.
set -uo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "${SHARED_PRODUCT:-$root}" || exit 1
read -ra buck <<< "${SHARED_BUCK2:-$root/tools/buck2}"
dl=(-c "rigor.dl_packages=selftest/scratch_shared/ok selftest/scratch_shared/again/ok")
out="$(mktemp -d)"
cleanup() { rm -rf selftest/scratch_shared "$out"; }
trap cleanup EXIT
fail() { echo "FAIL: $1" >&2; tail -n 40 "$2" >&2; exit 1; }
build() { local log=$1 mode=$2; shift 2; "${buck[@]}" build --target-platforms "toolchains//:linux_$mode" "$@" > "$log" 2>&1; }

product() { # product DIR: a small library, its shared object and the test that opens it
  mkdir -p "$1"
  cat > "$1/BUCK" <<'B'
load("@gate//rules:c.bzl", "c_library", "c_shared", "c_test")

c_library(name = "part", srcs = ["part.c"], headers = ["part.h"])
c_shared(name = "part_file", deps = [":part"], symbol = "part_table", max_bytes = 8192)
c_shared(name = "plain_file", deps = [":part"], symbol = "part_table", max_bytes = 8192, bytes = False)
c_library(name = "load", srcs = ["load.c"], headers = ["load.h"], system_libs = ["dl"])
c_test(name = "part_test", srcs = ["part_test.c"], deps = [":load", ":part_file_bytes"])
c_library(name = "text", srcs = ["text.c"], headers = ["text.h"])
c_shared(name = "text_file", deps = [":text"], symbol = "text_table", max_bytes = 8192)
c_test(name = "text_test", srcs = ["text_test.c"], deps = [":load", ":text", ":text_file_bytes"])
B
  cat > "$1/text.h" <<'C'
#ifndef TEXT_H
#define TEXT_H
#include <stddef.h>
typedef struct text_calls {
    size_t (*length)(const char *text);
    int (*compare)(const char *left, const char *right);
    int (*compare_first)(const char *left, const char *right, size_t length);
    char *(*find)(const char *text, int wanted);
    void *(*find_byte)(const void *bytes, int wanted, size_t length);
    int (*differ)(const void *left, const void *right, size_t length);
    void (*wipe)(void *bytes, size_t length);
    int (*sum)(const unsigned char *bytes, size_t length);
} text_calls;
extern const text_calls text_table;
#endif
C
  sed "s|DIR|$1|" > "$1/text.c" <<'C'
#define _GNU_SOURCE
#include "DIR/text.h"
#include <string.h>
#include <strings.h>
static int sum_of_a_copy(const unsigned char *bytes, size_t length) {
    unsigned char copy[32] = {0};
    int sum = 0;
    if (length > sizeof copy) return -1;
    memcpy(copy, bytes, length);
    for (size_t index = 0; index < sizeof copy; index++) sum += copy[index];
    explicit_bzero(copy, sizeof copy);
    return sum;
}
const text_calls text_table = {strlen, strcmp, strncmp, strchr, memchr, bcmp, explicit_bzero, sum_of_a_copy};
C
  sed "s|DIR|$1|" > "$1/text_test.c" <<'C'
#define _GNU_SOURCE
#include "DIR/load.h"
#include "DIR/text.h"
#include "DIR/text_file_bytes.h"
#include "ctest/ctest.h"
#include <string.h>
#include <strings.h>
enum { SIGNS = 4, PLACES = 4, TEXTS = 256 };
static const char sign[SIGNS] = {'\0', 'a', 'b', (char)0xff};
static char text[TEXTS][PLACES + 1];
static const text_calls *opened(ctest_t *t) {
    for (size_t number = 0; number < TEXTS; number++)
        for (size_t place = 0, rest = number; place < PLACES; place++, rest /= SIGNS) text[number][place] = sign[rest % SIGNS];
    const text_calls *found = load_symbol(text_file_bytes, text_file_bytes_len, "text_table");
    CHECK(t, found != NULL);
    return found;
}
static int side(int order) { return (order > 0) - (order < 0); }
static void t_pairs(ctest_t *t) {
    const text_calls *own = opened(t);
    size_t wrong = 0;
    if (own == NULL) return;
    for (size_t one = 0; one < TEXTS; one++) {
        for (size_t other = 0; other < TEXTS; other++) {
            wrong += side(own->compare(text[one], text[other])) != side(strcmp(text[one], text[other]));
            for (size_t length = 0; length <= PLACES + 1; length++) {
                wrong += side(own->compare_first(text[one], text[other], length)) != side(strncmp(text[one], text[other], length));
                wrong += (own->differ(text[one], text[other], length) != 0) != (memcmp(text[one], text[other], length) != 0);
            }
        }
    }
    CHECK_EQ_U64(t, wrong, 0);
}
static void t_singles(ctest_t *t) {
    const text_calls *own = opened(t);
    size_t wrong = 0;
    if (own == NULL) return;
    for (size_t one = 0; one < TEXTS; one++) {
        wrong += own->length(text[one]) != strlen(text[one]);
        for (size_t wanted = 0; wanted < SIGNS; wanted++) {
            wrong += own->find(text[one], sign[wanted]) != strchr(text[one], sign[wanted]);
            for (size_t length = 0; length <= PLACES; length++)
                wrong += own->find_byte(text[one], sign[wanted], length) != memchr(text[one], sign[wanted], length);
        }
    }
    CHECK_EQ_U64(t, wrong, 0);
    CHECK(t, own->find_byte("ab", 'b' + 256, 2) != NULL && own->find("ab", 'b' + 256) != NULL);
}
static void t_wipes(ctest_t *t) {
    const text_calls *own = opened(t);
    unsigned char bytes[8] = "abcdefg";
    if (own == NULL) return;
    own->wipe(bytes + 1, 5);
    CHECK_EQ_MEM(t, bytes, sizeof bytes, "a\0\0\0\0\0g", sizeof bytes);
    CHECK_EQ_I64(t, own->sum((const unsigned char *)"\1\2\3", 3), 6);
}
CTEST_SUITE("text", {"pairs", t_pairs}, {"singles", t_singles}, {"wipes", t_wipes})
C
  cat > "$1/part.h" <<'C'
#ifndef PART_H
#define PART_H
typedef struct part_row {
    const char *name;
    int (*add)(int left, int right);
} part_row;
extern const part_row part_table;
#endif
C
  sed "s|DIR|$1|" > "$1/part.c" <<'C'
#include "DIR/part.h"
static int part_add(int left, int right) { return left + right; }
const part_row part_table = {"part", part_add};
C
  cat > "$1/load.h" <<'C'
#ifndef LOAD_H
#define LOAD_H
#include <stddef.h>
const void *load_symbol(const unsigned char *bytes, size_t size, const char *symbol);
#endif
C
  sed "s|DIR|$1|" > "$1/load.c" <<'C'
#define _GNU_SOURCE
#include "DIR/load.h"
#include <dlfcn.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>
const void *load_symbol(const unsigned char *bytes, size_t size, const char *symbol) {
    char path[64];
    int file = memfd_create("part", 0);
    if (file < 0 || write(file, bytes, size) != (ssize_t)size) return NULL;
    if (snprintf(path, sizeof path, "/proc/self/fd/%d", file) < 0) return NULL;
    void *opened = dlopen(path, RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
    return opened == NULL ? NULL : dlsym(opened, symbol);
}
C
  sed "s|DIR|$1|" > "$1/part_test.c" <<'C'
#include "DIR/load.h"
#include "DIR/part_file_bytes.h"
#include "ctest/ctest.h"
typedef struct row {
    const char *name;
    int (*add)(int left, int right);
} row;
static void t_opens(ctest_t *t) {
    const row *found = load_symbol(part_file_bytes, part_file_bytes_len, "part_table");
    CHECK(t, found != NULL);
    if (found == NULL) return;
    CHECK_EQ_I64(t, found->add(2, 3), 5);
    CHECK_EQ_I64(t, found->name[0], 'p');
}
static void t_hides(ctest_t *t) { CHECK(t, load_symbol(part_file_bytes, part_file_bytes_len, "part_add") == NULL); }
CTEST_SUITE("part", {"opens", t_opens}, {"hides", t_hides})
C
}

cell="$(sed -n '/^\[cells\]/,/^\[cell_aliases\]/s/^ *\([a-z]*\) = \.$/\1/p' .buckconfig)"
for place in selftest/scratch_shared/ok selftest/scratch_shared/again/ok; do product "$place"; done
for mode in release san; do
  build "$out/$mode" "$mode" "${dl[@]}" --out "$out/$mode.results" "$cell//selftest/scratch_shared/ok:part_test_results" || fail "the test did not build in $mode" "$out/$mode"
  results=$(find "$out/$mode.results" -type f -name '*.jsonl' -o -type f -path "$out/$mode.results" | head -1)
  [ "$(grep -c '"pass"' "$results")" = 2 ] || fail "opening the file failed in $mode" "$results"
  echo "opened with dlopen and called in $mode"
  # The seven functions that the gate brings, called in the opened file, answer like those of the C library for every text of four signs. One that
  # had become a call of itself would not come back, or give a wrong answer (clang makes `return 0` of such a strlen).
  build "$out/$mode" "$mode" "${dl[@]}" --out "$out/$mode.text" "$cell//selftest/scratch_shared/ok:text_test_results" || fail "the test of the text functions did not build in $mode" "$out/$mode"
  results=$(find "$out/$mode.text" -type f -name '*.jsonl' -o -type f -path "$out/$mode.text" | head -1)
  [ "$(grep -c '"pass"' "$results")" = 3 ] || fail "the text functions of a file are wrong in $mode" "$results"
  echo "the seven text functions of the gate, called in the opened file in $mode"
done
for place in ok again/ok; do
  build "$out/log" release "${dl[@]}" --out "$out/${place%%/*}.sum" "$cell//selftest/scratch_shared/$place:part_file[sha256]" || fail "no digest of $place" "$out/log"
done
cmp -s "$out/ok.sum" "$out/again.sum" || fail "two folders, two digests" <(cat "$out/ok.sum" "$out/again.sum")
echo "the same digest in two folders: $(cat "$out/ok.sum")"

# bytes = False: the same file, and no library with its bytes in any mode. The checks of such a file are among the refused ones below.
build "$out/log" release "${dl[@]}" --out "$out/plain.sum" "$cell//selftest/scratch_shared/ok:plain_file[sha256]" || fail "no file without its bytes" "$out/log"
cmp -s "$out/ok.sum" "$out/plain.sum" || fail "bytes = False makes another file" <(cat "$out/ok.sum" "$out/plain.sum")
for mode in release san fuzz; do
  "${buck[@]}" targets --target-platforms "toolchains//:linux_$mode" "${dl[@]}" "$cell//selftest/scratch_shared/ok:" > "$out/log" 2>&1 || fail "the targets of $mode cannot be read" "$out/log"
  grep -q ':part_file_bytes$' "$out/log" || fail "no bytes in $mode" "$out/log"
  grep -q ':plain_file$' "$out/log" || fail "bytes = False makes no file in $mode" "$out/log"
  if grep -q ':plain_file_bytes' "$out/log"; then fail "bytes = False makes bytes in $mode" "$out/log"; fi
done
echo "bytes = False: the same file, and no target with its bytes"

# A third-party library brings only the functions that are used: mbedtls's hash comes without its clock, its random bytes and its allocator.
# What the hash itself asks for beyond the four memory functions comes from the gate.
mkdir -p selftest/scratch_shared/hash
cat > selftest/scratch_shared/hash/BUCK <<'B'
load("@gate//rules:c.bzl", "c_library", "c_shared")

c_library(name = "hash", srcs = ["hash.c"], deps = ["@gate//third_party/mbedtls:mbedtls"])
c_shared(name = "hash_file", deps = [":hash"], symbol = "shown", max_bytes = 32768)
c_library(name = "number", srcs = ["number.c"], deps = ["@gate//third_party/mbedtls:mbedtls"])
c_shared(name = "number_file", deps = [":number"], symbol = "shown", max_bytes = 32768)
B
cat > selftest/scratch_shared/hash/hash.c <<'C'
#include <stddef.h>
#include "mbedtls/sha256.h"
int shown(const unsigned char *bytes, size_t length, unsigned char *digest);
int shown(const unsigned char *bytes, size_t length, unsigned char *digest) { return mbedtls_sha256(bytes, length, digest, 0); }
C
cat > selftest/scratch_shared/hash/number.c <<'C'
#include <stddef.h>
#include "mbedtls/bignum.h"
int shown(mbedtls_mpi *number, const unsigned char *bytes, size_t length);
int shown(mbedtls_mpi *number, const unsigned char *bytes, size_t length) { return mbedtls_mpi_read_binary(number, bytes, length); }
C
for mode in release san; do
  build "$out/log" "$mode" "$cell//selftest/scratch_shared/hash:hash_file" || fail "a file that hashes did not build in $mode" "$out/log"
  echo "a file with only the hash of mbedtls in $mode"
done

# The code of the text functions is read too: bcmp goes to the program's memcmp, and no other asks for a function, is called or jumped to. The same source without what keeps
# the compiler from it shows that this reading sees such a call: there the loop of explicit_bzero is a call of memset.
# A call through a register names no function; one more function that is handed another shows that it is seen as well.
"${buck[@]}" build --target-platforms toolchains//:linux_release --show-full-output toolchains//:llvm > "$out/llvm" 2> "$out/log" || fail "no tools" "$out/log"
objdump="$(awk '$1 ~ /:llvm$/ { print $2 }' "$out/llvm")/bin/llvm-objdump"
calls_in() { # calls_in FILE: the calls, the jumps to the start of a function and the names that code asks for
  "$objdump" -dr --no-show-raw-insn "$1" > "$out/code" || fail "the code cannot be read" "$out/code"
  grep -q '<explicit_bzero>:' "$out/code" || fail "the code has no explicit_bzero" "$out/code"
  grep -E 'R_X86_64_|[[:space:]]call|<[a-z_]+>$' "$out/code"
}
strays() { # strays: in the code read last, what a function other than bcmp asks for, calls, or jumps to by name or through a register
  awk '/^[0-9a-f]+ </ { here = $2 } here != "<bcmp>:" && (/R_X86_64_/ || /[[:space:]]call/ || /[[:space:]]jmpq?[[:space:]]+\*/ || /<[a-z_]+>$/)' "$out/code"
}
mkdir -p selftest/scratch_shared/plain
printf 'load("@gate//rules:c.bzl", "c_library")\nc_library(name = "plain", srcs = ["plain.c"])\nc_library(name = "handed", srcs = ["handed.c"])\n' > selftest/scratch_shared/plain/BUCK
sed 's/volatile //' "$root/toolchains/shared/text.c" > selftest/scratch_shared/plain/plain.c
{ cat "$root/toolchains/shared/text.c"; printf '\nint handed(int (*which)(void));\nint handed(int (*which)(void)) {\n    return which() + 1;\n}\n'; } > selftest/scratch_shared/plain/handed.c
build "$out/log" release "${dl[@]}" --out "$out/text.o" "$cell//selftest/scratch_shared/ok:text_file[text]" || fail "no text functions" "$out/log"
build "$out/log" release --out "$out/plain.a" "$cell//selftest/scratch_shared/plain:plain" || fail "no text functions with plain flags" "$out/log"
build "$out/log" release --out "$out/handed.a" "$cell//selftest/scratch_shared/plain:handed" || fail "no text functions with a call through a register" "$out/log"
calls_in "$out/text.o" > "$out/calls" || fail "bcmp does not go to memcmp" "$out/code"
in_bcmp="$(awk '/^[0-9a-f]+ </ { here = $2 } here == "<bcmp>:"' "$out/code")"
grep -qE 'R_X86_64_[A-Z0-9]+[[:space:]]+memcmp-0x[0-9a-f]+$' <<< "$in_bcmp" || fail "bcmp does not go to memcmp" "$out/code"
[ "$(grep -c 'R_X86_64_' <<< "$in_bcmp")" = 1 ] && [ "$(grep -cE '[[:space:]](call|jmp)' <<< "$in_bcmp")" = 1 ] || fail "bcmp does more than ask memcmp" "$out/code"
strays > "$out/calls"
[ ! -s "$out/calls" ] || fail "a text function other than bcmp calls a function" "$out/calls"
calls_in "$out/plain.a" > "$out/calls" || fail "the reading does not see the call that a compiler makes of a loop" "$out/code"
grep -q 'memset' "$out/calls" || fail "the loop of explicit_bzero did not become memset" "$out/calls"
strays > "$out/calls"
grep -q 'memset' "$out/calls" || fail "the reading of the other functions does not see memset" "$out/code"
calls_in "$out/handed.a" > "$out/calls" || fail "the reading does not see a call through a register" "$out/code"
strays > "$out/calls"
grep -qE '[[:space:]]callq?[[:space:]]+\*%' "$out/calls" || fail "the reading does not see a call through a register" "$out/code"
echo "no text function but bcmp, which goes to memcmp, calls a function, and such a call would be seen"

# A wipe of memory that nobody reads any more stays in the finished file, which has no names: a call there leads to code that writes a zero byte
# before it returns. In the file, only the wipe of the local copy calls such code; the table has the address of it and no call.
wipes() { # wipes FILE: the calls that lead to a written zero byte
  "$objdump" -d --no-show-raw-insn "$1" > "$out/code" || fail "the code cannot be read" "$out/code"
  awk '
    $1 ~ /^[0-9a-f]+:$/ { line[++lines] = $0; at[substr($1, 1, length($1) - 1)] = lines }
    $2 ~ /^call/ { sub(/^0x/, "", $3); called[$3] = $0 }
    END {
      for (place in called)
        for (one = at[place]; one && one <= lines && line[one] !~ /[[:space:]]ret/; one++)
          if (line[one] ~ /movb[[:space:]]+\$0x0, /) { print called[place]; break }
    }' "$out/code"
}
build "$out/log" release "${dl[@]}" --out "$out/text.so" "$cell//selftest/scratch_shared/ok:text_file" || fail "no file" "$out/log"
[ "$(wipes "$out/text.so" | wc -l)" = 1 ] || fail "the wipe of a local copy is not in the file" "$out/code"
build "$out/log" release "${dl[@]}" --out "$out/part.so" "$cell//selftest/scratch_shared/ok:part_file" || fail "no file" "$out/log"
[ -z "$(wipes "$out/part.so")" ] || fail "a wipe is seen where there is none" "$out/code"
[ "$(grep -cE '[[:space:]]ret' "$out/code")" = 1 ] || fail "a file has more functions than its own" "$out/code"
echo "a wipe stays in the built file, and a file has only the text functions that it uses"

mkdir -p selftest/scratch_shared/bad
cat > selftest/scratch_shared/bad/BUCK <<'B'
load("@gate//rules:c.bzl", "c_library", "c_shared")

[
    [
        c_library(name = part, srcs = [part + ".c"]),
        c_shared(name = part + "_file", deps = [":" + part], symbol = "shown", max_bytes = 8192),
    ]
    for part in ["asks", "brings", "weak", "beside", "deep", "state", "zero", "thread", "early", "ifunc", "inner", "large", "absent", "named", "constant", "frame", "mixed", "start", "end", "nearby", "length"]
]
[c_shared(name = part + "_plain", deps = [":" + part], symbol = "shown", max_bytes = 8192, bytes = False) for part in ["asks", "brings", "state", "early", "large", "absent"]]
c_library(name = "needs", srcs = ["deep.c"], system_libs = ["pthread"])
c_shared(name = "needs_file", deps = [":needs"], symbol = "shown", max_bytes = 8192)
B
mkdir -p selftest/scratch_shared/bad_dl
printf 'load("@gate//rules:c.bzl", "c_library")\nc_library(name = "opens", srcs = ["opens.c"], system_libs = ["dl"])\n' > selftest/scratch_shared/bad_dl/BUCK
echo 'int opens_none(void); int opens_none(void) { return 0; }' > selftest/scratch_shared/bad_dl/opens.c
cd selftest/scratch_shared/bad || exit 1
echo '#include <stdlib.h>
void *shown(void); void *shown(void) { return malloc(8); }' > asks.c
echo 'long getrandom(void *bytes, unsigned long size, unsigned flags); long getrandom(void *bytes, unsigned long size, unsigned flags) {
    (void)bytes; (void)flags; return (long)size; }
int shown(void); int shown(void) { char byte = 0; return (int)getrandom(&byte, 1, 0); }' > brings.c
echo 'int abs(int number); __attribute__((weak)) int abs(int number) { return number; }
int shown(void); int shown(void) { return abs(3); }' > weak.c
echo '#include <string.h>
size_t shown(const char *text); size_t shown(const char *text) { return strlen(text) + strcspn(text, "a"); }' > nearby.c
echo '#include <stddef.h>
size_t strlen(const char *text); size_t strlen(const char *text) { return text[0] == 0 ? 0 : 1; }
size_t shown(const char *text); size_t shown(const char *text) { return strlen(text); }' > length.c
echo 'int calloc_first(void); int calloc_first(void) { return 1; }
static int time(void) { return 2; }
int shown(void); int shown(void) { return calloc_first() + time(); }' > beside.c
echo '#include <stdio.h>
static int inner(int number) { return puts(number ? "one" : "two"); }
int shown(int number); int shown(int number) { return inner(number); }' > deep.c
echo 'static int counted_up = 7; int shown(void); int shown(void) { return ++counted_up; }' > state.c
echo 'static int counted_zero; int shown(void); int shown(void) { return ++counted_zero; }' > zero.c
echo 'static _Thread_local int counted_thread; int shown(void); int shown(void) { return ++counted_thread; }' > thread.c
echo 'int shown(void); int shown(void) { return 0; }
__attribute__((constructor, used)) static void before(void) { __asm__ volatile("nop"); }' > early.c
echo 'static int one(void) { return 1; }
static int (*choose(void))(void) { return one; }
int shown(void) __attribute__((ifunc("choose")));' > ifunc.c
echo 'static int one(void) { return 1; }
static int (*choose(void))(void) { return one; }
static int hidden(void) __attribute__((ifunc("choose")));
int shown(void); int shown(void) { return hidden(); }' > inner.c
echo 'static int counted_named __attribute__((section("mydata"))) = 7; int shown(void); int shown(void) { return ++counted_named; }' > named.c
echo 'static int counted_constant __attribute__((section(".rodata"))) = 7; int shown(void); int shown(void) { return ++counted_constant; }' > constant.c
echo 'static int counted_frame __attribute__((section(".eh_frame_hdr"))) = 7; int shown(void); int shown(void) { return ++counted_frame; }' > frame.c
echo '__asm__(".section .text.w,\"awx\",@progbits\ncounted_mixed: .long 7\n.text\n");
extern int counted_mixed __attribute__((visibility("hidden")));
int shown(void); int shown(void) { return ++counted_mixed; }' > mixed.c
echo 'static volatile const int zero = 0;
void _init(void); void _init(void) { (void)zero; }
int shown(void); int shown(void) { return 0; }' > start.c
echo 'static volatile const int zero = 0;
void _fini(void); void _fini(void) { (void)zero; }
int shown(void); int shown(void) { return 0; }' > end.c
echo 'extern const unsigned char shown[9000]; const unsigned char shown[9000] = {1, [8999] = 2};' > large.c
echo 'int other(void); int other(void) { return 0; }' > absent.c
cd ../../.. || exit 1
refused() { # refused MODE TARGET WORDS
  local log="$out/$1.${2/:/_}.log"
  if build "$log" "$1" "$cell//selftest/scratch_shared/$2"; then fail "$2 was built in $1" "$log"; fi
  grep -qF -- "$3" "$log" || fail "$2 was refused in $1 for another reason than: $3" "$log"
  echo "refused in $1: $2 ($3)"
}
for mode in release san; do
  refused $mode bad:asks_file 'it asks for malloc;'
  refused $mode bad:deep_file 'it asks for puts;'
  refused $mode bad:brings_file 'it brings its own getrandom;'
  refused $mode bad:weak_file 'it brings its own abs;'
  refused $mode bad:nearby_file 'it asks for strcspn;'
  refused $mode bad:length_file 'it brings its own strlen;' # the gate brings these, a library does not
  build "$out/log" $mode "$cell//selftest/scratch_shared/bad:beside_file" || fail "names that only resemble the C library's were refused in $mode" "$out/log"
  refused $mode bad:ifunc_file 'when it is loaded (ifunc): shown'
  refused $mode bad:inner_file 'when it is loaded (ifunc)'
  refused $mode bad:mixed_file 'can be written and run'
  refused $mode bad:start_file 'it runs code when it is loaded or unloaded (INIT)'
  refused $mode bad:end_file 'it runs code when it is loaded or unloaded (FINI)'
  refused $mode bad:absent_file "to symbol 'shown' failed: symbol not defined"
  refused $mode hash:number_file 'it asks for calloc;' # what is used of such a library is still refused
  refused $mode bad:needs_file 'links system libraries or flags'
  refused $mode bad:asks_plain 'it asks for malloc;' # bytes = False
  refused $mode bad:brings_plain 'it brings its own getrandom;'
  refused $mode bad:absent_plain "to symbol 'shown' failed: symbol not defined"
done
# fuzz makes no file. Its graph can still be read with a library that takes the bytes in it, and the text there is no program.
"${buck[@]}" targets --target-platforms toolchains//:linux_fuzz "${dl[@]}" --show-target-hash "$cell//selftest/scratch_shared/ok/..." > "$out/log" 2>&1 ||
  fail "the graph of fuzz cannot be read" "$out/log"
grep -q ':part_file_bytes ' "$out/log" || fail "the graph of fuzz lacks the bytes" "$out/log"
build "$out/log" fuzz "${dl[@]}" --out "$out/absent.c" "$cell//selftest/scratch_shared/ok:part_file_bytes__gen[c]" || fail "no bytes in fuzz" "$out/log"
if grep -qi "0x7f, *0x45, *0x4c, *0x46" "$out/absent.c"; then fail "fuzz has the bytes of a program" "$out/absent.c"; fi
grep -qi "0x63, *0x5f, *0x73" "$out/absent.c" || fail "fuzz lacks the text" "$out/absent.c"

# In san the sanitizer itself brings writable tables and constructors, so these are the matter of the release build, the one that ships.
refused release bad:state_file 'it has data that stays writable: counted_up'
refused release bad:zero_file 'it has data that stays writable: counted_zero'
refused release bad:named_file 'it has data that stays writable: counted_named'
refused release bad:constant_file 'it has data that stays writable: counted_constant'
refused release bad:frame_file 'it has data that stays writable: counted_frame'
refused release bad:thread_file 'it has thread data'
refused release bad:early_file 'it runs code when it is loaded or unloaded (INIT_ARRAY)'
refused release bad:large_file 'max_bytes is 8192'
refused release bad:state_plain 'it has data that stays writable: counted_up' # bytes = False
refused release bad:early_plain 'it runs code when it is loaded or unloaded (INIT_ARRAY)'
refused release bad:large_plain 'max_bytes is 8192'
refused release bad_dl:opens 'dl_packages does not name its package'

# -ldl serves a whole program: a library beside the named one, or the program itself, may not use it without declaring it. Nor may a program
# in which nobody declares it: a weak name links there too, and in san a plain one.
mkdir -p selftest/scratch_shared/sly
cat > selftest/scratch_shared/sly/BUCK <<'B'
load("@gate//rules:c.bzl", "c_binary", "c_library", "c_test")

c_library(name = "sly", srcs = ["sly.c"], headers = ["sly.h"])
c_binary(name = "beside", srcs = ["beside.c"], deps = [":sly", "//selftest/scratch_shared/ok:load"])
c_library(name = "versioned", srcs = ["versioned.c"], headers = ["versioned.h"])
c_binary(name = "aged", srcs = ["aged.c"], deps = [":versioned", "//selftest/scratch_shared/ok:load"])
c_binary(name = "alone", srcs = ["alone.c"])
c_binary(name = "itself", srcs = ["itself.c"], deps = ["//selftest/scratch_shared/ok:load"])
c_binary(name = "honest", srcs = ["honest.c"], deps = ["//selftest/scratch_shared/ok:load"])
c_test(name = "sly_test", srcs = ["sly_test.c"], deps = [":sly", "//selftest/scratch_shared/ok:load"])
c_library(name = "words", srcs = ["words.c"], headers = ["words.h"])
c_binary(name = "reads", srcs = ["reads.c"], deps = [":words"])
c_binary(name = "spells", srcs = ["spells.c"])
c_binary(name = "hosts", srcs = ["hosts.c"])
c_perf(name = "words_cost", module = ":words", srcs = ["words_cost.c"], sizes = [1, 2], seed = 1)
B
sed -i 's/"c_binary", "c_library", "c_test"/"c_binary", "c_library", "c_perf", "c_test"/' selftest/scratch_shared/sly/BUCK
cd selftest/scratch_shared/sly || exit 1
echo 'int sly_opens(void);' > sly.h
echo '#include "selftest/scratch_shared/sly/sly.h"
#include <dlfcn.h>
int sly_opens(void) { return dlopen("libm.so.6", RTLD_NOW) != 0; }' > sly.c
echo '#include "selftest/scratch_shared/ok/load.h"
#include "selftest/scratch_shared/sly/sly.h"
int main(void) { return load_symbol(0, 0, "x") != 0 && sly_opens(); }' > beside.c
echo '#include "selftest/scratch_shared/ok/load.h"
#include <dlfcn.h>
int main(void) { return load_symbol(0, 0, "x") != 0 && dlsym(0, "x") != 0; }' > itself.c
echo 'void *versioned_opens(const char *path, int how) __asm__("dlopen@GLIBC_2.2.5");' > versioned.h
echo '#include "selftest/scratch_shared/sly/versioned.h"
int versioned_calls(void);
int versioned_calls(void) { return versioned_opens("libm.so.6", 2) != 0; }' > versioned.c
echo '#include "selftest/scratch_shared/ok/load.h"
int versioned_calls(void);
int main(void) { return load_symbol(0, 0, "x") != 0 && versioned_calls(); }' > aged.c
echo '__attribute__((weak)) void *dlopen(const char *path, int how);
int main(void) { return dlopen != 0 && dlopen("libm.so.6", 2) != 0; }' > alone.c
echo '#include "selftest/scratch_shared/ok/load.h"
int main(void) { return load_symbol(0, 0, "x") != 0; }' > honest.c
echo '#include "ctest/ctest.h"
#include "selftest/scratch_shared/ok/load.h"
#include "selftest/scratch_shared/sly/sly.h"
static void t_sly(ctest_t *t) { CHECK(t, load_symbol(0, 0, "x") == 0 || sly_opens() == 0); }
CTEST_SUITE("sly", {"sly", t_sly})' > sly_test.c
echo 'int words_open(void);' > words.h
echo '#include "selftest/scratch_shared/sly/words.h"
#include <iconv.h>
int words_open(void) {
    iconv_t opened = iconv_open("UTF-8", "OURS");
    return iconv_close(opened);
}' > words.c
echo '#include "selftest/scratch_shared/sly/words.h"
int main(void) { return words_open(); }' > reads.c
echo '#include <stdio.h>
int main(void) { FILE *file = fopen("words", "r,ccs=OURS"); return file == NULL ? 0 : fclose(file); }' > spells.c
echo '#define _GNU_SOURCE
#include <netdb.h>
#include <stddef.h>
int main(void) { struct addrinfo *found = NULL; if (getaddrinfo("localhost", NULL, NULL, &found) == 0) freeaddrinfo(found); return 0; }' > hosts.c
echo '#include "ctest/perf.h"
#include "selftest/scratch_shared/sly/words.h"
size_t perf_gen(uint64_t seed, size_t n, char *out, size_t cap) { (void)seed; if (cap < n) return 0; for (size_t i = 0; i < n; i++) out[i] = 1; return n; }
uint64_t perf_run(const char *in, size_t len) { return (uint64_t)words_open() + len + (uint64_t)in[0]; }' > words_cost.c
cd ../../.. || exit 1
sed -i 's/, system_libs = \["dl"\])/, system_libs = ["dl"], visibility = ["PUBLIC"])/' selftest/scratch_shared/ok/BUCK
for mode in release san; do
  for target in beside itself aged alone; do
    if build "$out/log" $mode "${dl[@]}" "$cell//selftest/scratch_shared/sly:${target}_needed"; then fail "$target was taken in $mode" "$out/log"; fi
    grep -qE "dl_check: .*selftest/scratch_shared/sly:(sly asks for dlopen|itself asks for dlsym|versioned asks for dlopen|alone asks for dlopen)" "$out/log" || fail "$target was refused for another reason" "$out/log"
    echo "refused in $mode: $target uses dl without declaring it"
  done
  if build "$out/log" $mode "${dl[@]}" "$cell//selftest/scratch_shared/sly:sly_test_results"; then fail "the sly test was run in $mode" "$out/log"; fi
  for target in reads spells; do
    if build "$out/log" $mode "$cell//selftest/scratch_shared/sly:${target}_needed"; then fail "$target was taken in $mode" "$out/log"; fi
    grep -qE "dl_check: .*sly:(words asks for iconv_open|spells has the text \",ccs=\")" "$out/log" || fail "$target was refused for another reason" "$out/log"
    echo "refused in $mode: $target opens a character set without declaring dl"
  done
  build "$out/log" $mode "$cell//selftest/scratch_shared/sly:hosts_needed" || fail "getaddrinfo was refused in $mode" "$out/log"
  build "$out/log" $mode "${dl[@]}" "$cell//selftest/scratch_shared/sly:honest_needed" || fail "an honest program was refused in $mode" "$out/log"
done

# The programs of c_perf and c_sim are read before they run, and so is the soak of a simulation.
if build "$out/log" release "$cell//selftest/scratch_shared/sly:words_cost_perf"; then fail "a c_perf that opens a character set was run" "$out/log"; fi
grep -q "dl_check: .*sly:words asks for iconv_open" "$out/log" || fail "the c_perf was refused for another reason" "$out/log"
echo "refused in release: a c_perf with iconv_open"
mkdir -p selftest/scratch_shared/sim
cp -R "$root/selftest/sim/toy" "$root/selftest/sim/clean" selftest/scratch_shared/sim/
sed -i 's|selftest/scratch_sim|selftest/scratch_shared/sim|' selftest/scratch_shared/sim/*/*
echo '__attribute__((weak)) void *dlopen(const char *path, int how);
int world_opens(void);
int world_opens(void) { return dlopen != 0 && dlopen("libm.so.6", 2) != 0; }' >> selftest/scratch_shared/sim/clean/world.c
for asked in "release sim" "san sim" "release sim[soak]"; do
  read -r mode target <<< "$asked"
  if build "$out/log" "$mode" -c rigor.sim_soak_days=1 "$cell//selftest/scratch_shared/sim/clean:$target"; then fail "a world with dlopen was run: $asked" "$out/log"; fi
  grep -q "dl_check: .*sim/clean:sim__bin asks for dlopen" "$out/log" || fail "the world was refused for another reason: $asked" "$out/log"
  echo "refused in $mode: $target with dlopen in its world"
done

# What the link itself never makes is shown to the check by stand-ins for its tools: each prints what lies in a file named after its question.
stand_in() { # stand_in TOOL: answers -p, -t, -R, -h (objdump) or shown, asked, brought, all (nm)
  cat > "$out/$1" <<S
#!/bin/bash
question=\$1
[ "\${0##*/}" != nm ] || case "\$*" in *--extern-only*) question=brought ;; *--defined-only*) question=shown ;; *--undefined-only*) question=asked ;; *) question=all ;; esac
[ "\$question" != "\$(cat "$out/dies" 2> /dev/null)" ] || exit 139
cat "$out/said.\$question" 2> /dev/null || true
S
  chmod +x "$out/$1"
}
stand_in objdump; stand_in nm
head_good='    LOAD off    0x0 vaddr 0x0 paddr 0x0 align 2**12
         filesz 0x100 memsz 0x100 flags r--
    LOAD off    0x100 vaddr 0x2000 paddr 0x2000 align 2**12
         filesz 0x100 memsz 0x1000 flags rw-
   RELRO off    0x100 vaddr 0x2000 paddr 0x2000 align 2**0
         filesz 0x100 memsz 0x1000 flags r--'
judge() { bash "$root/rules/shared_check.sh" "$out/objdump" "$out/nm" "$out/copy" "$1" shown 8192 "$out/nm" "$out/made" "$out/sum" "$out/libc" "$out/nm" 2> "$out/told"; }
printf 'getrandom\nstrlen\nmemcpy\n' > "$out/libc"
printf '#!/bin/bash\ncp "$4" "$3"\n' > "$out/copy"; chmod +x "$out/copy"
fresh() { rm -f "$out"/said.* "$out/dies" "$out/made" "$out/sum"; echo "$head_good" > "$out/said.-p"; echo shown > "$out/said.shown"; }
told() { # told WORDS: what the stand-ins say is refused, with these words and no others
  if judge release; then fail "the check took: $1" "$out/told"; fi
  grep -qF -- "$1" "$out/told" || fail "the check did not say: $1" "$out/told"
  [ "$(wc -l < "$out/told")" = 1 ] || fail "more than one fault told for: $1" "$out/told"
  [ ! -e "$out/sum" ] || fail "a digest was written for: $1" "$out/told"
  echo "refused: $1"
}
fresh; judge release || fail "a right file was refused" "$out/told"
fresh; echo second >> "$out/said.shown"; told 'it shows second shown , not exactly shown'
fresh; printf 'ours\n' > "$out/said.brought"; judge release || fail 'a function of its own was refused' "$out/told"
fresh; printf 'strlen\nmemcpy\nours\n' > "$out/said.brought"; told 'it brings its own memcpy strlen;'
fresh; echo '  NEEDED  libm.so.6' >> "$out/said.-p"; told 'it needs the library libm.so.6'
fresh; echo '  RUNPATH  /somewhere' >> "$out/said.-p"; told 'it has the RUNPATH /somewhere'
fresh; echo '  RPATH  /somewhere' >> "$out/said.-p"; told 'it has the RPATH /somewhere'
fresh; echo '  INTERP off    0x0 vaddr 0x0 paddr 0x0 align 2**0' >> "$out/said.-p"; told 'it names a program interpreter'
fresh; echo '  TEXTREL  0x0' >> "$out/said.-p"; told 'its code is changed when it is loaded'
fresh; echo '0000 R_X86_64_IRELATIVE *ABS*' > "$out/said.-R"; told 'when it is loaded (ifunc): IRELATIVE'
fresh; sed -i '/RELRO/,$d' "$out/said.-p"; told 'it has data that stays writable'
fresh; sed -i 's/RELRO off    0x100 vaddr 0x2000/RELRO off    0x100 vaddr 0x2008/' "$out/said.-p"; told 'it has data that stays writable'
fresh; printf '   STACK off    0x0 vaddr 0x0 paddr 0x0 align 2**0\n         filesz 0x0 memsz 0x0 flags rwx\n' >> "$out/said.-p"; told 'its STACK can be written and run'
fresh; : > "$out/said.-p"; told 'it has no segment to load'
for key in INIT FINI INIT_ARRAY FINI_ARRAY PREINIT_ARRAY; do
  fresh; echo "  $key  0x1000" >> "$out/said.-p"; told "it runs code when it is loaded or unloaded ($key)"
done
for name in malloc getrandom strcmp dlopen; do fresh; echo "$name@GLIBC_2.2.5" > "$out/said.asked"; told "it asks for $name;"; done
fresh; printf 'memcpy@GLIBC_2.14\nmemset\nmemmove\nmemcmp\n' > "$out/said.asked"; judge release || fail "the four memory functions were refused" "$out/told"
fresh; printf '     TLS off    0x100 vaddr 0x2000 paddr 0x2000 align 2**2\n         filesz 0x0 memsz 0x4 flags r--\n' >> "$out/said.-p"; told 'it has thread data'
fresh; echo '0000000000001000 i shown_by_choice' > "$out/said.all"; told 'when it is loaded (ifunc): shown_by_choice'
printf '#!/bin/bash\nhead -c 8193 /dev/zero > "$3"\n' > "$out/copy"; fresh; told 'it has 8193 bytes, max_bytes is 8192'
printf '#!/bin/bash\nhead -c 8192 /dev/zero > "$3"\n' > "$out/copy"; fresh; judge release || fail "a file of exactly max_bytes was refused" "$out/told"
printf '#!/bin/bash\ncp "$4" "$3"\n' > "$out/copy"
for question in -p -t -R shown asked brought all; do
  fresh; echo "$question" > "$out/dies"
  if judge release; then fail "a tool that dies at $question was not noticed" "$out/told"; fi
  [ ! -e "$out/sum" ] && [ ! -e "$out/made" ] || fail "a file was written although a tool died at $question" "$out/told"
done
# This proves that no file is made, not which line sees it: an objdump that dies at -p leaves no segments, so "no segment to load" refuses
# the file even where the line that reads -p does not look at the exit code.
echo "refused: a tool that dies at any of its seven questions"

: > "$out/first"; : > "$out/second"
dl_judge() { bash "$root/rules/dl_check.sh" "$out/nm" "$out/made" one "$out/first" two "$out/second" 2> "$out/told"; }
fresh; dl_judge || fail "files that ask for nothing were refused" "$out/told"
for name in __duplocale __uselocale __freelocale __backtrace_symbols __fork dlopenly dlclose dlerror my_iconv_open iconv iconv_close getpwent_ours getenv pthread_create textdomain; do
  fresh; echo "$name" > "$out/said.asked"; dl_judge || fail "$name was refused" "$out/told"
done
# Every name, written out here once more: a name that is lost from the check is red.
opens="dlopen dlmopen dlsym dlvsym dlsym@GLIBC_2.2.5 _dl_open _dl_sym __libc_dlopen_mode __libc_dlsym
iconv_open __gconv_open gettext dgettext dcgettext ngettext dngettext dcngettext bind_textdomain_codeset setlocale newlocale
_nss_files_getpwnam_r __nss_configure_lookup getpw getnameinfo getaddrinfo_a gethostid getlogin getlogin_r cuserid grantpt openpty forkpty
getgrouplist initgroups innetgr ether_hostton ether_ntohost glob glob64 wordexp ruserok ruserok_af iruserok iruserok_af rcmd rcmd_af rexec rexec_af
backtrace pthread_exit pthread_cancel thrd_exit
__newlocale __dcgettext __dgettext __backtrace __getlogin_r_chk __internal_setnetgrent __internal_getnetgrent_r __internal_endnetgrent __pthread_unwind
__pthread_unwind_next __ivaliduser callrpc clnt_create getrpcport getpublickey getsecretkey getnetname host2netname user2netname netname2host netname2user
authdes_create authdes_pk_create authdes_getucred"
for table in pw gr sp sg host net netgr proto serv rpc alias; do opens+=" get${table}ent get${table}ent_r set${table}ent end${table}ent"; done
for name in getpwnam getpwuid getgrnam getgrgid getspnam getsgnam gethostbyname gethostbyname2 gethostbyaddr getnetbyname getnetbyaddr getprotobyname \
  getprotobynumber getservbyname getservbyport getrpcbyname getrpcbynumber getaliasbyname; do opens+=" $name ${name}_r"; done
for name in $opens; do
  fresh; echo "$name" > "$out/said.asked"
  if dl_judge; then fail "$name was not noticed" "$out/told"; fi
  [ "$(grep -cF " asks for ${name%%@*}, and" "$out/told")" = 2 ] || fail "not both files were named for $name" "$out/told"
done
echo "refused: $(wc -w <<< "$opens") names that open a library"
# And not from this list alone: of all names that the pinned glibc exports, none may be another form of a refused one (__NAME, __NAME_chk).
build "$out/log" release --out "$out/exported" toolchains//:libc_symbols || fail "no list of what glibc exports" "$out/log"
refused_of() { # refused_of FILE: which names of FILE dl_check refuses
  fresh; cp "$1" "$out/said.asked"
  dl_judge || sed -n 's/^dl_check: one asks for \(.*\), and does not declare.*/\1/p' "$out/told" | tr ' ' '\n' | sort -u
}
sed -E 's/^_+//; s/_chk$//' "$out/exported" | sort -u > "$out/plain"
refused_of "$out/plain" > "$out/plain.refused"
refused_of "$out/exported" > "$out/exported.refused"
awk 'NR == FNR { refused[$1]; next } { plain = $1; sub(/^_+/, "", plain); sub(/_chk$/, "", plain) } plain in refused' "$out/plain.refused" "$out/exported" |
  sort -u | comm -23 - "$out/exported.refused" > "$out/slipped"
[ "$(wc -l < "$out/exported.refused")" -gt 100 ] || fail "too few names of glibc were refused" "$out/exported.refused"
[ ! -s "$out/slipped" ] || fail "another form of a refused name is not refused" "$out/slipped"
grep -qx __newlocale "$out/exported.refused" || fail "the list of what glibc exports has no __newlocale" "$out/exported.refused"
echo "refused: $(wc -l < "$out/exported.refused") of the $(wc -l < "$out/exported") names that glibc exports, in each of their forms"
fresh; echo getaddrinfo@GLIBC_2.2.5 > "$out/said.asked"; dl_judge || fail "getaddrinfo was refused" "$out/told"
for who in one two; do grep -qx "known: $who asks for getaddrinfo" "$out/made" || fail "the list does not say that $who asks for getaddrinfo" "$out/made"; done
fresh; printf 'getaddrinfo\ndlmopen\n' > "$out/said.asked"
if dl_judge; then fail "getaddrinfo hid dlmopen" "$out/told"; fi
echo 'mode r,ccs=OURS' > "$out/second"
fresh; if dl_judge; then fail "a mode of fopen with a character set was not noticed" "$out/told"; fi
[ "$(cat "$out/told")" = 'dl_check: two has the text ",ccs=", for which fopen opens a library, and does not declare system_libs = ["dl"]' ] || fail "the wrong file was named" "$out/told"
rm "$out/second"
if dl_judge; then fail "a file that cannot be read was not noticed" "$out/told"; fi
: > "$out/second"
fresh; echo dlopen > "$out/said.asked"; echo asked > "$out/dies"
if dl_judge; then fail "dl_check did not notice that nm died" "$out/told"; fi
[ ! -e "$out/made" ] || fail "dl_check wrote its list although nm died" "$out/told"
echo "refused: an nm that dies when dl_check asks it"

# The check asks a file alone only when one call of nm for all files says that it is worth it. This stand-in answers as llvm-nm does: a FILE holds the
# names that it asks for, each under its "MEMBER:" when it is an archive. A line in "$out/calls" for each call. $out/fault spoils the
# answer with the file in front, $out/early the first one, for all files at once.
cat > "$out/nm_of_files" <<S
#!/bin/bash
echo call >> "$out/calls"
front="" files=()
for word; do case "\$word" in --print-file-name) front=yes ;; --*) ;; *) files+=("\$word") ;; esac; done
if [ -n "\$front" ]; then . "$out/fault"; elif [ "\${#files[@]}" -gt 1 ]; then . "$out/early"; fi
for file in "\${files[@]}"; do
  if [ -n "\$front" ]; then awk -v path="\$file" '/:\$/ { member = \$0; next } { print path ":" member " " \$0 }' "\$file"
  else [ "\${#files[@]}" = 1 ] || printf '\n%s:\n' "\$file"; cat "\$file"; fi
done
S
chmod +x "$out/nm_of_files"
many() { # many COUNT: "$out/many" with COUNT files that ask for nothing of the list, and `list`, the arguments for them
  local at
  rm -rf "$out/many" "$out/calls" "$out/made"; mkdir "$out/many"; list=(); : > "$out/fault"; : > "$out/early"
  for ((at = 1; at <= $1; at++)); do printf 'part.o:\nmemcpy\nmy_dlopen_%s\n' "$at" > "$out/many/$at.a"; list+=("t$at" "$out/many/$at.a"); done
}
of_files() { bash "$root/rules/dl_check.sh" "$out/nm_of_files" "$out/made" "${list[@]}" 2> "$out/told"; }
wanted() { # wanted WHAT TEXT: exactly the lines of TEXT were told, "-" for none
  [ "$(cat "$out/told")" = "$([ "$2" = - ] || sed -E 's/^(.*)$/dl_check: \1, and does not declare system_libs = ["dl"]/' <<< "$2")" ] || fail "$1: other words, or in another order" "$out/told"
}
for count in 8 80; do
  many "$count"; echo getaddrinfo >> "$out/many/7.a"; of_files || fail "getaddrinfo in one of $count files was refused" "$out/told"
  [ "$(tail -n +"$((count + 1))" "$out/made")" = "known: t7 asks for getaddrinfo" ] || fail "the list of $count files does not name the one that asks for getaddrinfo" "$out/made"
  wc -l < "$out/calls" > "$out/calls.$count"
done
cmp -s "$out/calls.8" "$out/calls.80" || fail "nm is called more often for more files" "$out/calls"
echo "nm is called $(cat "$out/calls.80") times for 8 files and for 80 files with getaddrinfo in one"

# A name of the list is found behind an allowed one, wherever it is: in the same file, in the last one, weak or with a version, in an archive or an object, in
# a file whose path has a space and a colon, and in a file that is there twice. All are named, in the order of the files.
many 60
echo getaddrinfo >> "$out/many/2.a"
printf 'one.o:\ngetaddrinfo\ntwo.o:\ndlsym@GLIBC_2.2.5\ndlmopen\n' > "$out/many/30.a"
printf 'dlvsym\n' > "$out/many/a b: c.o"; list+=(odd "$out/many/a b: c.o" again "$out/many/30.a")
printf 'getaddrinfo\n' > "$out/many/a b"; list+=(short "$out/many/a b")
printf 'last.o:\nmemcpy\nsetlocale\n' > "$out/many/last.a"; list+=(last "$out/many/last.a")
if of_files; then fail "names behind getaddrinfo were not noticed" "$out/told"; fi
wanted "names behind getaddrinfo" $'t30 asks for dlmopen dlsym\nodd asks for dlvsym\nagain asks for dlmopen dlsym\nlast asks for setlocale'
[ "$(tail -n +65 "$out/made")" = $'known: t2 asks for getaddrinfo\nknown: t30 asks for getaddrinfo\nknown: again asks for getaddrinfo\nknown: short asks for getaddrinfo' ] ||
  fail "the list names others for getaddrinfo" "$out/made"
# A header of nm that looks like a name counts as before, also where the answer with the file in front does not have it.
many 9; printf '_dl_part.o:\n' > "$out/many/9.a"; echo getaddrinfo >> "$out/many/1.a"
if of_files; then fail "a member with a name of the list was not noticed" "$out/told"; fi
wanted "a member with a name of the list" 't9 asks for _dl_part.o:'
# So does a header that is a name before its "@": the file is named beside one that really asks, and in the list beside a name that only looks alike.
many 9; printf 'dlopen@part.o:\n' > "$out/many/4.a"; echo dlopen >> "$out/many/9.a"
if of_files; then fail "a member with a versioned name was not noticed" "$out/told"; fi
wanted "a member with a versioned name" $'t4 asks for dlopen\nt9 asks for dlopen'
many 9; printf 'getaddrinfo@part.o:\n' > "$out/many/4.a"; echo my_getaddrinfo >> "$out/many/9.a"
of_files || fail "a member with the name of getaddrinfo was refused" "$out/told"
[ "$(tail -n +10 "$out/made")" = "known: t4 asks for getaddrinfo" ] || fail "the list does not name the member with the name of getaddrinfo" "$out/made"
# A version, and nothing else, makes a file worth asking.
many 9; echo getaddrinfo >> "$out/many/1.a"; echo dlsym@GLIBC_2.2.5 >> "$out/many/3.a"
if of_files; then fail "a name with a version was not noticed" "$out/told"; fi
wanted "a name with a version" 't3 asks for dlsym'
echo "refused: names of the list behind an allowed one, in any of many files"

# An answer with the file in front that lacks a name, or a file, hides nothing.
many 9; echo getaddrinfo >> "$out/many/1.a"; echo dlopen >> "$out/many/9.a"
echo 'files=("${files[0]}")' > "$out/fault"
if of_files; then fail "nm named the file of getaddrinfo only, and dlopen was not noticed" "$out/told"; fi
[ "$(cat "$out/told")" = 'dl_check: the files ask for a name that none of them asks for alone' ] || fail "other words for a name that nm lost" "$out/told"
echo dlopen >> "$out/many/5.a"
for fault in 'files=()' 'cat "${files[4]}"; unset "files[4]"' 'front=""'; do # no answer, one file without its path in front, all of them so
  echo "$fault" > "$out/fault"
  if of_files; then fail "dlopen was not noticed when nm did: $fault" "$out/told"; fi
  wanted "an nm that does: $fault" $'t5 asks for dlopen\nt9 asks for dlopen'
done
# The first answer may stop early: what comes after that is found all the same, and named in the list.
many 9; echo getaddrinfo >> "$out/many/1.a"; echo '_dl_part: more' >> "$out/many/8.a"; echo dlopen >> "$out/many/9.a"; echo 'files=("${files[0]}")' > "$out/early"
if of_files; then fail "the first answer stopped after getaddrinfo, and dlopen was not noticed" "$out/told"; fi
wanted "a first answer that stops after getaddrinfo" $'t8 asks for _dl_part: more\nt9 asks for dlopen'
many 9; echo dlopen >> "$out/many/1.a"; echo getaddrinfo >> "$out/many/9.a"; echo 'files=("${files[0]}")' > "$out/early"
if of_files; then fail "the first answer stopped after dlopen, and that was not noticed" "$out/told"; fi
wanted "a first answer that stops after dlopen" 't1 asks for dlopen'
[ "$(tail -n +10 "$out/made")" = "known: t9 asks for getaddrinfo" ] || fail "the first answer stopped early, and the list lacks getaddrinfo" "$out/made"
rm "$out/made"; echo 'exit 139' > "$out/fault"
if of_files; then fail "dl_check did not notice that nm died at its second question" "$out/told"; fi
[ ! -e "$out/made" ] || fail "dl_check wrote its list although nm died at its second question" "$out/told"
echo "refused: an nm that dies, or does not say all, when it is asked for the files"
echo "shared: all good"

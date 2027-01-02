"""One text for every flavour of an object (docs/promise.md, "One text, one program").

The release build compiles a source more than once: for a program, and with the flags of a flavour (`-fPIC`) for a shared object. Such a flag
may change the macros of the compiler, and then the source is two programs. A proof, a comparison or a check of the callers reads one text, so
the action that preprocesses it does so for every flavour that the toolchain has. Where the texts differ, two lines in front of the text say so and name
the first place; the runner refuses such a text (promise/two_texts.h)."""

# Stands in a compile command where the build has the flags of the flavour: after the flags of the library, before those of the source.
_SLOT = "@flavour@"

def flavours(toolchain):
    """The flags of each flavour but the plain one, as one word for `flavoured`: each flavour ends with a semicolon."""
    # Without flags of its own a toolchain has the one of the prelude, as rules/facts.bzl reads it. selftest/promise.sh is red when the objects have others.
    words = ""
    for name, flags in sorted((toolchain.compiler_flavor_flags or {"pic": ["-fPIC"]}).items()):
        for flag in flags:
            if type(flag) != "string" or ";" in flag or " " in flag:
                fail("the flavour {} has a flag that the gate cannot hand on: {}".format(name, flag))
        words += " ".join(flags) + ";"
    return words

def text_words(database, source):
    """What `flavoured` needs for one source of a compilation database: the flavours, and the compile command without its output. These are the words of
    the objects that the build links (selftest/same_commands.jq compares them), so nobody else puts such a command together."""
    command = source.cxx_compile_cmd
    return cmd_args(flavours(database.toolchain), command.base_compile_cmd, command.argsfile.cmd_form, _SLOT, source.args)

# `flavour_dir` is a directory for the other texts, which the script makes before. No text with a difference leaves without the two lines: when they
# cannot be written, `flavoured` fails, and its caller must not keep the text.
FLAVOUR_SHELL = r"""flavour_text() { # flavour_text FLAGS TEXT WORD...: preprocess to TEXT with the command of these words
  flavour_flags=$1 flavour_out=$2 flavour_left=$(($# - 2))
  shift 2
  while [ "$flavour_left" -gt 0 ]; do
    # shellcheck disable=SC2086 # the flags of a flavour are words without blanks
    if [ "$1" = '@flavour@' ]; then set -- "$@" $flavour_flags; else set -- "$@" "$1"; fi
    shift
    flavour_left=$((flavour_left - 1))
  done
  "$@" -E -o "$flavour_out"
}
flavour_plain() { # flavour_plain TEXT: the number that counts the macros of the compiler itself is no part of the program
  sed 's|^# [0-9][0-9]* "<built-in>"|# 1 "<built-in>"|' "$1"
}
flavour_skip() { # flavour_skip TEXT LINE: the number of the line marker that stands there for empty lines that are left out
  sed -n "$2"'s/^# \([0-9][0-9]*\) "[^"]*"$/\1/p' "$1"
}
flavour_place() { # flavour_place TEXT OTHER LINE: the line marker for the place where LINE, the first that differs, stands in the source
  flavour_at=$(sed -n "1,$(($3 - 1))p" "$1" | sed -n '/^# [0-9][0-9]* "/=' | tail -n 1)
  flavour_marker=$(sed -n "${flavour_at:?}p" "$1")
  flavour_number=${flavour_marker#??}
  flavour_number=$((${flavour_number%% *} + $3 - flavour_at - 1))
  flavour_one=$(flavour_skip "$1" "$3") flavour_two=$(flavour_skip "$2" "$3")
  if [ -n "$flavour_one" ] && [ -n "$flavour_two" ]; then
    flavour_number=$((flavour_one < flavour_two ? flavour_one : flavour_two))
  fi
  flavour_file=${flavour_marker#*'"'}
  case ${flavour_file##*'"'} in *3*) flavour_system=' 3' ;; *) flavour_system='' ;; esac
  flavour_file=${flavour_file%'"'*}
  printf '# %s "%s"%s\n' "$flavour_number" "$flavour_file" "$flavour_system"
}
flavoured() { # flavoured TEXT FLAVOURS WORD...: the plain text, with two lines in front when another flavour gives another one
  flavour_result=$1 flavour_all=$2
  shift 2
  flavour_text '' "$flavour_result" "$@" || return 1
  flavour_plain "$flavour_result" > "$flavour_dir/plain.i" || return 1
  while [ -n "$flavour_all" ]; do
    flavour_text "${flavour_all%%;*}" "$flavour_dir/raw.i" "$@" && flavour_plain "$flavour_dir/raw.i" > "$flavour_dir/other.i" || return 1
    flavour_all=${flavour_all#*;}
    flavour_code=0
    LC_ALL=C cmp "$flavour_dir/plain.i" "$flavour_dir/other.i" > "$flavour_dir/said" 2>&1 || flavour_code=$?
    [ "$flavour_code" != 0 ] || continue
    [ "$flavour_code" = 1 ] || return 1
    flavour_line=$(sed -n 's/.*line \([0-9][0-9]*\)$/\1/p' "$flavour_dir/said")
    flavour_sum=$(sed '/^# [0-9]/d' "$flavour_dir/other.i" | sha256sum) || return 1
    printf '#pragma gate two_texts %s\n' "${flavour_sum%% *}" > "$flavour_dir/marked.i" && (flavour_place "$flavour_result" "$flavour_dir/other.i" "$flavour_line") >> "$flavour_dir/marked.i" &&
      cat "$flavour_result" >> "$flavour_dir/marked.i" && cp "$flavour_dir/marked.i" "$flavour_result" || return 1
    return 0
  done
}
"""

"""The comparison's own way to read a promise (docs/promise.md, "Running in a grade").

The base of a comparison has no targets, so no header maps and no compile command: both sides are read from the unpacked trees instead. The release
build may give another text than that, when the text depends on the place where it is read. Then a comparison would judge a promise that nobody
ships, so such a text has no answer:

- The head has targets. Its text in this way must be the text of the release build, word for word, or the action fails.
- No text may depend on its place: that is what makes the base, which cannot be held against a build, the text of the build that it had. It asks for
  no file, it gives the same words with another order of the folders, and it takes no file that the build would make. A head that does is an
  error, so it never becomes a base. A base that does, from before this rule, gets a line in front of it that the runner answers with `undecided`."""

# Uses `refuse`, `tool_paths` and `flavoured`, and the variables of _PREPROCESS in rules/grade_promises.bzl. `why` is empty, or the
# reason why a text depends on its place, and `where` is the line marker for it.
# No quote stands behind a backslash: Buck2 drops that backslash, in a raw text too (selftest/promise_readings.sh looks for it).
READING_SHELL = r"""reading_text() { # reading_text ROOT SOURCE TEXT FILES WORD...: the text of SOURCE, and the files it was made of. ROOT holds the product in
  # a folder with the name of its cell, so __FILE__ is what it is in the release build: without the cell in the file itself, and with it in a header
  reading_root=$1 reading_source=$2 reading_out=$3 reading_files=$4
  shift 4
  (cd "$reading_root" && flavoured "$reading_out" "$flavours" "$clang" --sysroot="$sysroot" "@$flags" @flavour@ "-fmacro-prefix-map=$cell/=" \
    -MD -MT reading -MF "$reading_files" "$@" "$cell/$reading_source") 2> /dev/null
}
plain_text() { # plain_text TEXT: its words, without line markers, empty lines and the sum of the text of another flavour
  sed -e '/^# [0-9]/d' -e '/^[[:space:]]*$/d' -e 's/^\(#pragma gate two_texts\) .*/\1/' "$1"
}
same_words() {
  plain_text "$1" > "$scratch/one.txt" && plain_text "$2" > "$scratch/two.txt" || refuse "cannot compare two texts"
  cmp -s "$scratch/one.txt" "$scratch/two.txt"
}
reading_asks() { # reading_asks ROOT FILE: LINE WORD for the first word of a file, in a skipped branch too, that asks for its surroundings or may be a
  # piece of such a word
  (cd "$1" && "$clang" "@$flags" -fsyntax-only -Xclang -dump-raw-tokens -x c "$2") > "$scratch/words.txt" 2>&1 || refuse "cannot read the words of $2"
  [ ! -s "$1/$2" ] || LC_ALL=C grep -qaF 'Loc=<' "$scratch/words.txt" || refuse "the compiler gives no words of $2"
  LC_ALL=C awk '
    BEGIN { count = split("__has_include_next __has_embed __DATE__ __TIME__ __TIMESTAMP__", asking, " ") }
    /^raw_identifier \047/ {
      word = substr($0, 17); sub(/\047.*/, "", word); found = word == "include_next"
      for (i = 1; i <= count; i++) found = found || (word != "" && index(asking[i], word) == 1)
    }
    found && match($0, /Loc=<.*:[0-9]+:[0-9]+>$/) { split(substr($0, RSTART), part, ":"); print part[length(part) - 1], word; exit }' "$scratch/words.txt"
}
reading_made() { # reading_made ROOT FILE: whether the build of this tree makes a header with the name of FILE
  reading_build=$1/${2%/*}/BUCK reading_stem=${2##*/}
  [ -f "$reading_build" ] || return 1
  LC_ALL=C awk -v stem="${reading_stem%.h}" '
    /^[A-Za-z_]/ { end = /^c_event_module[[:space:]]*\(/ ? "_glue" : ""; makes = end != "" || /^(c_catalog|c_embed|c_enum)[[:space:]]*\(/ }
    makes { count = split($0, part, /"/); for (i = 2; i <= count; i += 2) if (part[i] end == stem) found = 1 }
    END { exit !found }' "$reading_build"
}
reading_file() { # reading_file ROOT FILE: sets `why` and `where` when a file makes the text depend on its place
  case $2 in
    "$headers"/* | "$sysroot"/* | "$resources"/*) return 0 ;;
    /* | ../* | */../* | *\\* | *'$'*) why="it takes a file from outside of the product: $2" where='# 1 "'"$source"'"'; return 0 ;;
    "./$cell"/* | "$cell"/*) reading_path=${2#./} ;;
    *) why="it takes a file from outside of the product: $2" where='# 1 "'"$source"'"'; return 0 ;;
  esac
  reading_said=$(reading_asks "$1" "$reading_path") || exit 1
  if [ -n "$reading_said" ]; then
    why="${reading_path#"$cell"/}:${reading_said%% *}: ${reading_said#* } asks for the place where the text is read, or is a piece of such a word"
    where='# '"${reading_said%% *}"' "'"${reading_path#"$cell"/}"'"'
  elif reading_made "$1" "$reading_path"; then
    why="${reading_path#"$cell"/} has the name of a header that the build makes" where='# 1 "'"${reading_path#"$cell"/}"'"'
  fi
}
steady_text() { # steady_text ROOT SOURCE TEXT [WORD]: writes TEXT, or none when SOURCE cannot be read, and sets `why` and `where`
  root=$1 source=$2 target=$3 why='' where=''
  shift 3
  reading_text "$root" "$source" "$target.tmp" "$scratch/files.txt" "-I./$cell" "-I$headers" "$@" && [ -s "$target.tmp" ] || { rm -f "$target.tmp"; return 0; }
  set -f
  for file in $(cat "$scratch/files.txt"); do
    case $file in reading: | \\) continue ;; esac
    reading_file "$root" "$file"
    [ -z "$why" ] || break
  done
  set +f
  if [ -z "$why" ]; then
    reading_text "$root" "$source" "$scratch/other.txt" "$scratch/files.txt" "-I$headers" -idirafter "./$cell" "$@" && same_words "$target.tmp" "$scratch/other.txt" ||
      why="it is another text when the folders of the headers have another order" where='# 1 "'"$source"'"'
  fi
  tool_paths "$target.tmp" > "$target.named" && sed 's|^\(# [0-9][0-9]* "\)\(\./\)\{0,1\}'"$cell"'/|\1|' "$target.named" > "$target" || refuse "cannot write the text of $source"
  rm -f "$target.tmp" "$target.named"
}
mark_base() { # mark_base TEXT: two lines in front of the text of a base that depends on its place (promise/two_texts.h)
  [ -s "$1" ] && [ -n "$why" ] || return 0
  sum=$(sha256sum < "$1") || refuse "cannot read a text of the base"
  printf '#pragma gate two_readings %s\n%s\n' "${sum%% *}" "$where" > "$1.marked" && cat "$1" >> "$1.marked" && mv "$1.marked" "$1" || refuse "cannot mark a text of the base"
}
words_apart() { # words_apart: the first place where the two texts of same_words differ
  diff "$scratch/one.txt" "$scratch/two.txt" | LC_ALL=C awk '
    /^[0-9]/ && hunks++ { exit }
    /^</ && one == "" { one = substr($0, 3, 200) }
    /^>/ && two == "" { two = substr($0, 3, 200) }
    END { print "`" one "` in the comparison, and `" two "` in the build" }'
}
hold_head() { # hold_head TEXT BUILT SOURCE: the text of the comparison's way is the one of the release build, or there is no answer. Without a text of the
  # release build there is none here either, and the judge says so
  [ -s "$2" ] || { rm -f "$1"; return 0; }
  [ -z "$why" ] || refuse "no answer for the promises of $3: $why"
  [ -s "$1" ] || refuse "no answer for the promises of $3: a comparison cannot read it without the build; include only headers that are files of the product"
  same_words "$1" "$2" || refuse "no answer for the promises of $3: a comparison reads another text than the release build: $(words_apart)"
}
"""

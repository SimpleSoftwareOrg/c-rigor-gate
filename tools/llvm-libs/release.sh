#!/usr/bin/env bash
# Publish the run-time libraries of the pinned LLVM tools as a pre-release of this repository, which toolchains/BUCK fetches by sha256 into the
# llvm tree (overlay_url). It builds the archive (tools/llvm-libs/build.sh) and refuses any sha256 other than the overlay_sha256 of toolchains/BUCK.
#
#   tools/llvm-libs/release.sh     needs docker, network access and gh (logged in, write access)
#
# The release tools-llvm-libs-<first 8 hex of the sha256> holds llvm-libs-x86_64-linux.tar.xz (lib/, licenses/, SOURCES) and SHA256SUMS. It is a
# pre-release and never the latest release.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
pin="$(sed -n -E 's/^ *overlay_sha256 = "([0-9a-f]{64})",$/\1/p' "$root/toolchains/BUCK")"
[ "$(printf '%s\n' "$pin" | wc -l)" -eq 1 ] && [ -n "$pin" ] || { echo "llvm-libs release: no single overlay_sha256 in toolchains/BUCK" >&2; exit 1; }
work="$(mktemp -d "${TMPDIR:-/tmp}/llvm-libs-release.XXXXXX")"
trap 'rm -rf "$work"' EXIT
"$root/tools/llvm-libs/build.sh" "$work" > /dev/null
(cd "$work" && sha256sum llvm-libs-x86_64-linux.tar.xz > SHA256SUMS)
built="$(cut -c1-64 "$work/SHA256SUMS")"
[ "$built" = "$pin" ] || { echo "llvm-libs release: the build gave $built, not $pin (toolchains/BUCK)" >&2; exit 1; }
tag="tools-llvm-libs-${pin:0:8}"
gh release create "$tag" --repo SimpleSoftwareOrg/c-rigor-gate --target main --prerelease --latest=false --title "$tag" \
  --notes "The run-time libraries of the pinned LLVM 19.1.7 tools (libstdc++, libgcc_s, zlib, zstd, libxml2, ICU 74, liblzma), from the Ubuntu 24.04 packages of the snapshot 20261210T000000Z, built by tools/llvm-libs/build.sh: each library under its soname, RUNPATH \$ORIGIN set on those that need another library of the set. toolchains/BUCK unpacks lib/ into the llvm tree. sha256 $pin. The packages' copyright files are in licenses/, and SOURCES names each package, its version, the sha256 of its .deb and the snapshot directory of its source." \
  "$work/llvm-libs-x86_64-linux.tar.xz" "$work/SHA256SUMS"

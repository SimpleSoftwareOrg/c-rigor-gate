#!/usr/bin/env bash
# tools/llvm-libs/build.sh DIR: build the run-time libraries of the pinned LLVM tools, reproducibly, into DIR/llvm-libs-x86_64-linux.tar.xz.
# The pinned LLVM 19.1.7 binaries (toolchains/BUCK) need libstdc++, libgcc_s, zlib and zstd, and ld.lld also libxml2, which brings ICU 74
# and liblzma. They look for them in $ORIGIN/../lib first (their RUNPATH), and the archive is unpacked there, into the llvm tree, so no tool
# takes any library but glibc from the machine it runs on (docs/toolchain.md, "Run-time libraries of the pinned tools").
# The packages are those of Ubuntu 24.04 in the signed Ubuntu snapshot of one day (the day of tools/worker-image/Dockerfile), by version.
# Each library is stored under its soname as a plain file. A library that needs another library of the set gets RUNPATH $ORIGIN (patchelf of
# the same snapshot), because the RUNPATH of a program only serves its own DT_NEEDED and not those of the libraries it loads.
# Beside lib/ the archive holds licenses/ (each package's copyright file) and SOURCES (package, version, source package, the sha256 of each
# .deb and where its source is). Every time is 0 and every owner root, so the same packages give the same bytes: the sha256 of the archive
# is the pin of toolchains/BUCK, and tools/llvm-libs/release.sh refuses any other.
# Needs docker and network access to the Docker Hub and snapshot.ubuntu.com.
set -euo pipefail
[ $# -eq 1 ] || { echo "usage: tools/llvm-libs/build.sh DIR" >&2; exit 2; }
mkdir -p "$1"
out="$(cd "$1" && pwd)"
base="ubuntu@sha256:b7521181b30c566b297c6b60a0a59124213353c05552c67c76285ffef2866486"
docker image inspect "$base" > /dev/null 2>&1 || docker pull -q "$base" > /dev/null
docker run --rm -i --pull=never -e SNAPSHOT=20261210T000000Z -e OWNER="$(id -u):$(id -g)" -v "$out:/out" "$base" bash -s <<'IN'
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive LC_ALL=C
libraries=(
  "libxml2=2.9.14+dfsg-1.3ubuntu3.10 libxml2.so.2"
  "libicu74=74.2-1ubuntu3.3 libicuuc.so.74 libicudata.so.74"
  "liblzma5=5.6.1+really5.4.5-1ubuntu0.4 liblzma.so.5"
  "zlib1g=1:1.3.dfsg-3.1ubuntu2.3 libz.so.1"
  "libzstd1=1.5.5+dfsg2-2ubuntu0.1 libzstd.so.1"
  "libstdc++6=14.2.0-4ubuntu2~24.04.1 libstdc++.so.6"
  "libgcc-s1=14.2.0-4ubuntu2~24.04.1 libgcc_s.so.1"
)
copyright_only=("gcc-14-base=14.2.0-4ubuntu2~24.04.1")
tools=("patchelf=0.18.0-1.1build1" "xz-utils=5.6.1+really5.4.5-1ubuntu0.4")
linked=(libxml2.so.2 libicuuc.so.74 libstdc++.so.6)
apt-get update -q > /dev/null
apt-get install -y -q --no-install-recommends ca-certificates > /dev/null
apt-get update -q --snapshot "$SNAPSHOT" > /dev/null
mkdir -p /debs /tools /stage /pack/lib /pack/licenses
chown _apt /debs /tools
packages=()
for entry in "${libraries[@]}"; do packages+=("${entry%% *}"); done
(cd /debs && apt-get download -q --snapshot "$SNAPSHOT" "${packages[@]}" "${copyright_only[@]}" > /dev/null)
(cd /tools && apt-get download -q --snapshot "$SNAPSHOT" "${tools[@]}" > /dev/null)
dpkg -i /tools/*.deb > /dev/null 2>&1
for deb in /debs/*.deb; do
  name="$(dpkg-deb -f "$deb" Package)"
  dpkg-deb -x "$deb" "/stage/$name"
  doc="/stage/$name/usr/share/doc/$name/copyright"
  if [ -f "$doc" ]; then cp "$doc" "/pack/licenses/$name.copyright"; fi
done
for entry in "${libraries[@]}"; do
  read -r package sonames <<< "$entry"
  name="${package%%=*}"
  for soname in $sonames; do
    found="$(find "/stage/$name" -name "$soname" \( -type f -o -type l \) | head -n 1)"
    [ -n "$found" ] || { echo "llvm-libs: no $soname in $package" >&2; exit 1; }
    cp -L "$found" "/pack/lib/$soname"
    chmod 0644 "/pack/lib/$soname"
  done
done
for soname in "${linked[@]}"; do patchelf --set-rpath '$ORIGIN' "/pack/lib/$soname"; done
for deb in /debs/*.deb; do
  source="$(dpkg-deb -f "$deb" Source)"
  source="${source:-$(dpkg-deb -f "$deb" Package)}"
  source="${source%% *}"
  prefix="${source:0:1}"
  [ "${source#lib}" = "$source" ] || prefix="${source:0:4}"
  printf '%s %s %s %s https://snapshot.ubuntu.com/ubuntu/%s/pool/main/%s/%s/\n' "$(dpkg-deb -f "$deb" Package)" "$(dpkg-deb -f "$deb" Version)" \
    "$source" "$(sha256sum "$deb" | cut -c1-64)" "$SNAPSHOT" "$prefix" "$source"
done | sort > /pack/SOURCES
for name in libxml2 libicu74 liblzma5 zlib1g libzstd1 gcc-14-base; do
  [ -f "/pack/licenses/$name.copyright" ] || { echo "llvm-libs: no copyright file of $name" >&2; exit 1; }
done
tar -C /pack --sort=name --owner=0 --group=0 --numeric-owner --mtime=@0 --mode=u=rwX,go=rX --format=gnu -cf - lib licenses SOURCES \
  | xz -9e -T1 > /out/llvm-libs-x86_64-linux.tar.xz
chown "$OWNER" /out/llvm-libs-x86_64-linux.tar.xz
IN
(cd "$out" && sha256sum llvm-libs-x86_64-linux.tar.xz)

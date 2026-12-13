# The worker image of the gate's remote execution: what an action needs besides the pinned toolchain trees, and nothing else.
# - The shell and basic tools of the action scripts: bash, coreutils, sed, mawk, grep, find, diff, tar, xz, gzip, lbzip2 (the
#   bzip2 program of this tar), unzip and zipinfo, zip.
# - git, and perl with its standard modules (perl-base alone has no File::Find): native/tests scripts run both inside actions.
# - The run-time libraries of the pinned LLVM: glibc, libstdc++, libgcc, zlib, zstd (in the base) and libxml2.
# - Those of system_libs = ["X11"] (rules/c.bzl): libX11, libxcb, libXau, libXdmcp.
# No file keeps a setuid or setgid bit: nothing in an action needs one.
# The base is pinned by digest (ubuntu 24.04, amd64) and the packages by version, fetched from the signed Ubuntu snapshot of one day. Only
# the packages reach the image, never the tools that fetched them, so tools/worker-image/build.sh gives the same image Id each time.
# Its Id, the sha256 of its configuration as docker save writes it, is tools/worker-image/image.id. A user of the image finds it as
# rigor-worker:<first 12 hex of the Id> and checks that content, never the name.
FROM ubuntu@sha256:b7521181b30c566b297c6b60a0a59124213353c05552c67c76285ffef2866486 AS fetch
ARG SNAPSHOT=20261210T000000Z
RUN apt-get update -q && apt-get install -y -q --no-install-recommends ca-certificates \
 && apt-get update -q --snapshot "$SNAPSHOT" \
 && mkdir /debs && cd /debs \
 && apt-get download --snapshot "$SNAPSHOT" \
      xz-utils=5.6.1+really5.4.5-1ubuntu0.4 \
      lbzip2=2.5-2.3 \
      unzip=6.0-28ubuntu4.1 \
      zip=3.0-13ubuntu0.3 \
      libxml2=2.9.14+dfsg-1.3ubuntu3.10 \
      libicu74=74.2-1ubuntu3.3 \
      libx11-6=2:1.8.7-1ubuntu0.1 \
      libx11-data=2:1.8.7-1ubuntu0.1 \
      libxcb1=1.15-1ubuntu2 \
      libxau6=1:1.0.9-1build6 \
      libxdmcp6=1:1.1.3-0ubuntu6 \
      libbsd0=0.12.1-1build1.1 \
      perl=5.38.2-3.2ubuntu0.7 \
      perl-modules-5.38=5.38.2-3.2ubuntu0.7 \
      libperl5.38t64=5.38.2-3.2ubuntu0.7 \
      libgdbm6t64=1.23-5.1build1 \
      libgdbm-compat4t64=1.23-5.1build1 \
      git=1:2.43.0-1ubuntu7.5 \
      git-man=1:2.43.0-1ubuntu7.5 \
      liberror-perl=0.17029-2 \
      libcurl3t64-gnutls=8.5.0-2ubuntu10.16 \
      libexpat1=2.6.1-2ubuntu0.9 \
      libgssapi-krb5-2=1.20.1-6ubuntu2.12 \
      libkrb5-3=1.20.1-6ubuntu2.12 \
      libk5crypto3=1.20.1-6ubuntu2.12 \
      libkrb5support0=1.20.1-6ubuntu2.12 \
      libkeyutils1=1.6.3-3build1 \
      libnghttp2-14=1.59.0-1ubuntu0.5 \
      libpsl5t64=0.21.2-1.1build1 \
      libbrotli1=1.1.0-2ubuntu0.1 \
      libldap2=2.6.10+dfsg-0ubuntu0.24.04.1 \
      libsasl2-2=2.1.28+dfsg1-5ubuntu3.2 \
      libsasl2-modules-db=2.1.28+dfsg1-5ubuntu3.2 \
      librtmp1=2.4+20151223.gitfa8646d.1-2build7 \
      libssh-4=0.10.6-2ubuntu0.6

FROM ubuntu@sha256:b7521181b30c566b297c6b60a0a59124213353c05552c67c76285ffef2866486
RUN --mount=type=bind,from=fetch,source=/debs,target=/debs \
    dpkg -i /debs/*.deb \
 && find / -xdev -type f -perm /6000 -exec chmod ug-s {} + \
 && rm -rf /usr/share/apport /usr/share/gcc /usr/share/gdb /var/log/* /var/cache/ldconfig/aux-cache /var/cache/debconf/*-old /var/lib/dpkg/*-old /tmp/*

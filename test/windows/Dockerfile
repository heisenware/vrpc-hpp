# Builds and runs the tests for Windows on a Linux machine (see test.sh)

# The compiler is MinGW-w64: it takes the _WIN32 paths of the headers and the
# Win32 and COM API, but it is not Visual Studio. CI builds with that one.
FROM fedora:42 AS build
RUN dnf install -y --setopt=install_weak_deps=False \
      mingw32-gcc-c++ mingw64-gcc-c++ \
      mingw32-openssl mingw64-openssl \
      mingw32-winpthreads-static mingw64-winpthreads-static \
  && dnf clean all

FROM debian:bookworm-slim AS run
RUN dpkg --add-architecture i386 \
  && apt-get update \
  && apt-get install -y --no-install-recommends wine wine64 wine32:i386 \
  && rm -rf /var/lib/apt/lists/*
ENV WINEDEBUG=-all WINEPREFIX=/opt/wine \
    WINEDLLOVERRIDES="mscoree=;mshtml=;winemenubuilder.exe="
# Sets Wine up once, instead of at every start
RUN wine wineboot --init && wineserver --wait

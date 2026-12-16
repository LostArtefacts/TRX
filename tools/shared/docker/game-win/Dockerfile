# TRX building toolchain.
#
# This is a multi-stage Docker image. It is designed to keep the final image
# size low. Each stage builds an external dependency. The final stage takes the
# artifacts (binaries, includes etc.) from previous stages and installs all the
# tools necessary to build TRX.

# MinGW
FROM ubuntu:26.10 AS mingw

# don't prompt during potential installation/update of tzinfo
ENV DEBIAN_FRONTEND=noninteractive
ENV TZ=Europe/Warsaw

RUN apt-get update \
    && apt-get upgrade -y \
    && apt-get install -y \
       gcc \
       gcc-mingw-w64-ucrt64 \
       g++-mingw-w64-ucrt64 \
       git \
       make



# pcre
FROM mingw AS pcre2
RUN git clone https://github.com/PCRE2Project/pcre2
RUN apt-get -y install libtool
RUN cd pcre2 \
    && autoreconf -fi \
    && ./configure \
        --host=x86_64-w64-mingw32ucrt \
        --prefix=/ext/ \
    && make -j 4 \
    && make install



# zlib
FROM mingw AS zlib
RUN git clone https://github.com/madler/zlib --branch=v1.3.1
RUN cd zlib \
    && make -f win32/Makefile.gcc \
        SHARED_MODE=1 \
        BINARY_PATH=/ext/bin \
        INCLUDE_PATH=/ext/include \
        LIBRARY_PATH=/ext/lib \
        PREFIX=x86_64-w64-mingw32ucrt- \
        -j 4 install



# librubberband
FROM mingw AS rubberband
RUN apt-get install -y \
    pkg-config \
    python3-pip \
    && python3 -m pip install --break-system-packages \
        meson \
        ninja
RUN git clone https://github.com/breakfastquay/rubberband --branch v4.0.0
COPY ./tools/shared/docker/game-win/meson_linux_mingw32_deps.txt /tmp/cross.txt
RUN cd rubberband \
    && meson setup build \
        --cross-file /tmp/cross.txt \
        --prefix=/ext/ \
        --libdir=lib \
        --default-library=static \
        -Dfft=builtin \
        -Dresampler=builtin \
        -Djni=disabled \
        -Dladspa=disabled \
        -Dlv2=disabled \
        -Dvamp=disabled \
        -Dcmdline=disabled \
        -Dtests=disabled \
    && ninja -C build \
    && ninja -C build install
# the generated file names neither the C++ runtime nor libm, which whoever
# links the static library has to be told about
RUN sed -i '/^Libs.private:/d' /ext/lib/pkgconfig/rubberband.pc \
    && echo 'Libs.private: -lstdc++ -lm' >> /ext/lib/pkgconfig/rubberband.pc



# libav
FROM mingw AS libav
RUN apt-get install -y \
    nasm \
    pkg-config \
    mingw-w64-tools
COPY --from=rubberband /ext/ /ext/
ENV PKG_CONFIG_PATH=/ext/lib/pkgconfig/
ENV PKG_CONFIG_LIBDIR=/ext/lib/pkgconfig/
RUN git clone \
    https://github.com/FFmpeg/FFmpeg
RUN cd FFmpeg && git checkout 066432ebcf
COPY --from=zlib /ext/ /usr/x86_64-w64-mingw32ucrt/
COPY ./tools/ffmpeg_flags.txt /tmp/ffmpeg_flags.txt
RUN cd FFmpeg \
    && ./configure \
        --arch=x86_64 \
        --target-os=mingw32 \
        --cross-prefix=x86_64-w64-mingw32ucrt- \
        --prefix=/ext/ \
        --cc=x86_64-w64-mingw32ucrt-gcc \
        --cxx=x86_64-w64-mingw32ucrt-g++ \
        --host-cc=gcc \
        --strip=x86_64-w64-mingw32ucrt-strip \
        --pkg-config=x86_64-w64-mingw32ucrt-pkg-config \
        --enable-static \
        --disable-shared \
        --pkg-config-flags=--static \
        --extra-cflags=-I/ext/include \
        --extra-ldflags=-L/ext/lib \
        $(cat /tmp/ffmpeg_flags.txt) \
    && make -j 4 \
    && make install



# SDL
FROM mingw AS sdl
RUN git clone https://github.com/libsdl-org/SDL -b SDL2
RUN apt-get install -y automake
RUN cd SDL \
    && aclocal -I acinclude \
    && autoconf \
    && mkdir build \
    && cd build \
    && ../configure \
        --host=x86_64-w64-mingw32ucrt \
        --build=x86_64-pc-mingw32ucrt \
        --prefix=/ext/ \
        --enable-shared \
        --enable-static \
    && make -j 4 \
    && make install

# SDL3 - Compiles fine, but meson cannot find it.
# TODO - fix that once SDL reaches maturity and releases 3.x as a stable version
# RUN git clone https://github.com/libsdl-org/SDL
# RUN apt-get install -y cmake
# RUN cd SDL \
#     && mkdir build \
#     && cd build \
#     && cmake .. \
#         --toolchain build-scripts/cmake-toolchain-mingw64-i686.cmake \
#         -DCMAKE_INSTALL_PREFIX=/ext/  \
#         -DCMAKE_BUILD_TYPE=Release \
#         -DSDL_VULKAN=ON \
#         -DSDL_TEST=ON \
#     && cmake --build . \
#     && make -j 4 \
#     && make install



# uthash
FROM mingw AS uthash

RUN mkdir /ext/
WORKDIR /tmp/

RUN apt-get install -y wget xz-utils
RUN wget https://github.com/troydhanson/uthash/archive/v2.3.0.tar.gz
RUN tar -xvf v2.3.0.tar.gz
RUN cp -rL uthash-2.3.0/* /ext/



# GLEW
FROM mingw AS glew
RUN git clone https://github.com/nigels-com/glew.git
RUN apt-get install -y \
    build-essential \
    libxmu-dev \
    libxi-dev \
    libgl-dev \
    python3
RUN cd glew/auto \
    && PYTHON=python3 make
RUN cat <<EOF >glew/config/Makefile.linux-mingw64ucrt
# For cross-compiling from Linux to Windows 64-bit using mingw64
# http://mingw-w64.org/
#
# Ubuntu/Debian:
# $ sudo apt install mingw-w64
# $ make SYSTEM=linux-mingw64ucrt

NAME      := glew32
HOST      := x86_64-w64-mingw32ucrt
GLEW_DEST ?= /usr/local/\$(HOST)
CC    := \$(HOST)-gcc
LD    := \$(HOST)-ld
LN    :=
STRIP :=
LDFLAGS.GL = -L/usr/\$(HOST)/lib -lopengl32 -lgdi32 -luser32 -lkernel32
CFLAGS.EXTRA  += -fno-builtin -fno-stack-protector -Wno-cast-function-type
WARN = -Wall -W
POPT = -O2
BIN.SUFFIX = .exe
LIB.SONAME    = lib\$(NAME).dll
LIB.DEVLNK    = lib\$(NAME).dll.a    # for mingw this is the dll import lib
LIB.SHARED    = \$(NAME).dll
LIB.STATIC    = lib\$(NAME).a        # the static lib will be broken
LDFLAGS.SO    = -nostdlib -shared -soname \$(LIB.SONAME) --out-implib lib/\$(LIB.DEVLNK)
EOF
RUN mkdir -p /ext/lib \
    && export \
        SYSTEM=linux-mingw64ucrt \
        GLEW_NO_GLU=-DGLEW_NO_GLU \
        GLEW_DEST=/ext \
    && cd glew \
    && make \
    && make install
RUN sed -i "s/Cflags: .*/\\0 -DGLEW_STATIC/" /ext/lib/pkgconfig/glew.pc

## Lua
FROM mingw AS lua
RUN apt-get update && apt-get install -y wget build-essential
RUN wget https://www.lua.org/ftp/lua-5.4.8.tar.gz \
    && tar xzf lua-5.4.8.tar.gz \
    && cd lua-5.4.8 \
    && make mingw CROSS=x86_64-w64-mingw32ucrt- CC="x86_64-w64-mingw32ucrt-gcc" \
    && make INSTALL_TOP=/ext TO_BIN="lua.exe luac.exe" install

# Provide pkg-config file for Lua
RUN mkdir -p /ext/lib/pkgconfig
COPY tools/shared/docker/lua.pc /ext/lib/pkgconfig/lua.pc




# TRX
FROM mingw

# set the build dir - actual files are mounted with a Docker volume
RUN mkdir /app
WORKDIR /app

# system dependencies
# configure pkgconfig manually
# https://bugs.debian.org/cgi-bin/bugreport.cgi?bug=967969
RUN apt-get install -y \
        mingw-w64-tools \
        pkg-config \
        upx \
        ccache \
        python3-pip \
    && python3 -m pip install --break-system-packages \
        pyjson5 \
        meson \
        ninja

COPY --from=lua /ext/ /ext/
COPY --from=pcre2 /ext/ /ext/
COPY --from=zlib /ext/ /ext/
COPY --from=libav /ext/ /ext/
COPY --from=sdl /ext/ /ext/
COPY --from=uthash /ext/ /ext/
COPY --from=glew /ext/ /ext/

ENV PKG_CONFIG_LIBDIR=/ext/lib/
ENV PKG_CONFIG_PATH=/ext/lib/pkgconfig/
ENV C_INCLUDE_PATH=/ext/include/
ENV PYTHONPATH=/app/tools/
ENV CCACHE_BASEDIR=/app/
ENV CCACHE_COMPILERCHECK=content
ENV CCACHE_DIR=/app/.cache/ccache/win
ENTRYPOINT ["/app/tools/shared/docker/game-win/entrypoint.sh"]

# The Linux AppImage's build (PLATFORM=linux, linux.mk): the PC game built on
# Ubuntu 22.04, so that it needs no newer C library than glibc 2.35 and runs on
# every Linux still supported (Ubuntu 22.04, Debian 12, Fedora, Arch, SteamOS...).
#   docker build --network=host -t pinballnx-linux switch_port/docker/linux
#   PINBALLNX_IMAGE=pinballnx-linux switch_port/docker/dk.sh 'make -C switch_port PLATFORM=linux ROM_DATA=import -j16 appimage'
# The program needs nothing beyond the C library: SDL2, curl, OpenSSL and zlib
# are linked in. SDL2 opens X11, Wayland, PulseAudio, PipeWire and ALSA of the
# system at run time, as it does in any build of it. (libdraco-dev: read_model,
# for the build that carries the models.)
#
# The same sources give the same AppImage, byte for byte, from an image built
# again later: Ubuntu's image by its digest and its packages as they were on
# one day (snapshot.ubuntu.com; its certificates first, from the archive: they
# do not reach the build). Move both on purpose, and the AppImage changes.
FROM ubuntu:22.04@sha256:f8094bc50f643efc04935a4bc01e4050c7e117cfaefc6653c8215aa876f7762f
ARG UBUNTU_SNAPSHOT=20261218T000000Z
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates \
 && sed -i -E "s#https?://(archive|security)\.ubuntu\.com/ubuntu/?#https://snapshot.ubuntu.com/ubuntu/$UBUNTU_SNAPSHOT/#" \
      /etc/apt/sources.list \
 && apt-get -o Acquire::Check-Valid-Until=false update \
 && apt-get install -y --no-install-recommends build-essential pkg-config python3 python3-pip libpng-dev \
    zlib1g-dev libssl-dev libdraco-dev squashfs-tools desktop-file-utils curl ca-certificates xz-utils file \
    libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxinerama-dev libxxf86vm-dev libxss-dev \
    libxfixes-dev libxkbcommon-dev libwayland-dev libwayland-bin wayland-protocols libdecor-0-dev \
    libegl-dev libgl-dev libgles-dev libdrm-dev libgbm-dev \
    libpulse-dev libasound2-dev libpipewire-0.3-dev libdbus-1-dev libudev-dev \
 && rm -rf /var/lib/apt/lists/*
# Pillow as the other image has it (Debian 12's 9.4.0): Ubuntu's 9.0 is too old
# for the build's scripts, and the same version makes the same pictures.
RUN echo "pillow==9.4.0 --hash=sha256:ed3e4b4e1e6de75fdc16d3259098de7c6571b1a6cc863b1a49e7d3d53e036070" >/tmp/req.txt \
 && pip3 install --no-cache-dir --only-binary=:all: --require-hashes -r /tmp/req.txt && rm /tmp/req.txt
# The licences of what is linked in, for the AppImage.
RUN mkdir -p /opt/licenses \
 && cp /usr/share/doc/libssl-dev/copyright /opt/licenses/OpenSSL-LICENSE.txt \
 && cp /usr/share/doc/zlib1g-dev/copyright /opt/licenses/zlib-LICENSE.txt
# SDL2, the same version as the Windows build's (zlib licence), static.
ARG SDL2_VERSION=2.32.10
ARG SDL2_SHA256=5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165
RUN curl -fsSL -o /tmp/sdl2.tar.gz \
      https://github.com/libsdl-org/SDL/releases/download/release-$SDL2_VERSION/SDL2-$SDL2_VERSION.tar.gz \
 && echo "$SDL2_SHA256  /tmp/sdl2.tar.gz" | sha256sum -c - \
 && mkdir /tmp/sdl2 && tar xzf /tmp/sdl2.tar.gz -C /tmp/sdl2 --strip-components=1 \
 && cd /tmp/sdl2 && ./configure --prefix=/opt/sdl2 --disable-shared --enable-static --disable-rpath \
 && make -j"$(nproc)" && make install \
 && cp LICENSE.txt /opt/licenses/SDL2-LICENSE.txt \
 && cd / && rm -rf /tmp/sdl2 /tmp/sdl2.tar.gz
# curl for the models' download: HTTPS only, with Ubuntu's OpenSSL, static. No
# certificates' path built in: nx_http.c finds the system's (NX_FIND_CA), and
# else OpenSSL's defaults (SSL_CERT_FILE, SSL_CERT_DIR) are used.
ARG CURL_VERSION=8.24.0
ARG CURL_SHA256=fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174
RUN curl -fsSL -o /tmp/curl.tar.xz https://github.com/curl/curl/releases/download/curl-$(echo $CURL_VERSION | tr . _)/curl-$CURL_VERSION.tar.xz \
 && echo "$CURL_SHA256  /tmp/curl.tar.xz" | sha256sum -c - \
 && mkdir /tmp/curl && tar xJf /tmp/curl.tar.xz -C /tmp/curl --strip-components=1 \
 && cd /tmp/curl && ./configure --prefix=/opt/curl --disable-shared --enable-static --with-openssl \
    --without-ca-bundle --without-ca-path --with-ca-fallback --without-libpsl --without-libidn2 --without-nghttp2 --without-brotli \
    --without-zstd --without-zlib --without-libssh2 --without-librtmp --disable-ldap --disable-ldaps --disable-rtsp \
    --disable-dict --disable-telnet --disable-tftp --disable-pop3 --disable-imap --disable-smtp --disable-gopher \
    --disable-mqtt --disable-smb --disable-file --disable-ftp --disable-ipfs --disable-websockets --disable-manual \
    --disable-docs \
 && make -j"$(nproc)" && make install \
 && cp COPYING /opt/licenses/curl-LICENSE.txt \
 && cd / && rm -rf /tmp/curl /tmp/curl.tar.xz
# The AppImage's runtime (type2-runtime, MIT): put before the packed folder.
# Only copied while building (audit_rom.sh runs it to unpack the AppImage).
ARG RUNTIME_RELEASE=20251108
ARG RUNTIME_SHA256=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
RUN mkdir -p /opt/appimage \
 && curl -fsSL -o /opt/appimage/runtime-x86_64 \
      https://github.com/AppImage/type2-runtime/releases/download/$RUNTIME_RELEASE/runtime-x86_64 \
 && echo "$RUNTIME_SHA256  /opt/appimage/runtime-x86_64" | sha256sum -c - \
 && curl -fsSL -o /opt/licenses/AppImage-runtime-LICENSE.txt \
      https://raw.githubusercontent.com/AppImage/type2-runtime/$RUNTIME_RELEASE/LICENSE \
 && echo "aa154fc9070614bbe7921f89db11efd1dba7a1f3a41685958110e2230f9c0ca1  /opt/licenses/AppImage-runtime-LICENSE.txt" \
    | sha256sum -c -
WORKDIR /work

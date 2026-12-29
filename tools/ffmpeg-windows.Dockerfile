# Makes the part of FFmpeg that kapc uses on Windows, with x264, Intel and NVIDIA. Ready builds have
# every format there is, and are 20 times as large.
#
#   docker build --file tools/ffmpeg-windows.Dockerfile --output build/ffmpeg tools
#
# The archive goes on the page of releases as ffmpeg-<version>, and cmake/Ffmpeg.cmake gets it there.
FROM debian:trixie AS build
RUN apt-get update && apt-get install --yes --no-install-recommends \
    ca-certificates cmake curl git make mingw-w64 nasm pkg-config xz-utils zip
ENV PREFIX=/out CROSS=x86_64-w64-mingw32 PKG_CONFIG_LIBDIR=/deps/lib/pkgconfig
WORKDIR /src

RUN git clone --quiet https://code.videolan.org/videolan/x264.git \
    && cd x264 && git checkout --quiet b35605ace3ddf7c1a5d67a2eb553f034aef41d55 \
    && ./configure --host=$CROSS --cross-prefix=$CROSS- --prefix=/deps --enable-static --disable-cli --bit-depth=8 \
    && make --jobs "$(nproc)" install

RUN git clone --quiet --depth 1 --branch v2.18.0 https://github.com/intel/libvpl.git \
    && cmake -S libvpl -B libvpl/build -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=x86_64 \
       -DCMAKE_C_COMPILER=$CROSS-gcc-posix -DCMAKE_CXX_COMPILER=$CROSS-g++-posix -DCMAKE_RC_COMPILER=$CROSS-windres \
       -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/deps -DCMAKE_INSTALL_LIBDIR=lib \
       -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTS=OFF -DBUILD_EXAMPLES=OFF -DINSTALL_EXAMPLES=OFF \
    && cmake --build libvpl/build --parallel --target install

RUN curl --silent --show-error --fail --location --remote-name https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz \
    && echo "1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433  ffmpeg-9.1.tar.xz" | sha256sum --check \
    && tar --extract --file ffmpeg-9.1.tar.xz
RUN git clone --quiet --depth 1 --branch n13.1.15.0 https://github.com/FFmpeg/nv-codec-headers.git \
    && make -C nv-codec-headers PREFIX=/deps install

# It makes some of its tables with a program that runs here.
RUN apt-get install --yes --no-install-recommends gcc libc6-dev
RUN cd ffmpeg-9.1 && ./configure --prefix=$PREFIX --target-os=mingw32 --arch=x86_64 --enable-cross-compile \
      --cross-prefix=$CROSS- --cc=$CROSS-gcc-posix --cxx=$CROSS-g++-posix --pkg-config=pkg-config --pkg-config-flags=--static \
      --extra-ldflags="-static -static-libgcc" --extra-libs="-lstdc++ -lwinpthread" \
      --enable-gpl --enable-version3 --enable-shared --disable-static --disable-programs --disable-doc --disable-debug \
      --disable-everything --disable-autodetect --disable-network --disable-avfilter --disable-swresample \
      --enable-libx264 --enable-ffnvcodec --enable-nvenc --enable-libvpl --enable-d3d11va --enable-dxva2 \
      --enable-encoder=libx264,h264_nvenc,hevc_nvenc,h264_qsv,hevc_qsv \
      --enable-decoder=h264,hevc,bmp,rawvideo --enable-parser=h264,hevc,bmp \
      --enable-indev=gdigrab --enable-w32threads \
      || { tail --lines 30 ffbuild/config.log; exit 1; }
RUN cd ffmpeg-9.1 && make --jobs "$(nproc)" install \
    && cp COPYING.GPLv3 $PREFIX/LICENSE.txt \
    && $CROSS-strip $PREFIX/bin/*.dll \
    && $CROSS-objdump --private-headers $PREFIX/bin/*.dll | grep "DLL Name" | sort --unique \
    && cd $PREFIX && rm --recursive --force lib/pkgconfig share && zip --quiet --recurse-paths /ffmpeg-9.1-kapc-windows-x64.zip .

FROM scratch
COPY --from=build /ffmpeg-9.1-kapc-windows-x64.zip /

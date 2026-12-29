# Makes the package for Debian and systems like it, on any computer with Docker:
#
#   docker build --platform linux/amd64 --file tools/linux.Dockerfile --output build/packages .
FROM debian:trixie AS build
RUN apt-get update && apt-get install --yes --no-install-recommends \
    ca-certificates cmake dpkg-dev file g++ git ninja-build pkg-config \
    qt6-base-dev qt6-base-private-dev qt6-declarative-dev qt6-declarative-private-dev \
    qt6-shadertools-dev \
    libatspi2.0-dev libavcodec-dev libavdevice-dev libavfilter-dev libavformat-dev libavutil-dev libswscale-dev \
    libcurl4-openssl-dev libpipewire-0.3-dev libwayland-dev libpulse-dev libsystemd-dev \
    libx11-dev libxcursor-dev libxext-dev libxfixes-dev libxi-dev libxrandr-dev libxss-dev libxtst-dev
ARG BETA=
COPY . /kapc
RUN cmake --preset release -S /kapc -DKAPC_BETA="$BETA" && cmake --build /kapc/build/release --target package

FROM scratch
COPY --from=build /kapc/build/release/*.deb /
